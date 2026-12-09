// Serialised request/response client for the ddc-host native-messaging port.
// One request is in flight at a time (DDC/CI is a single slow bus); queued writes
// to the same control are coalesced so a dragged slider only sends its latest value.

export class HostError extends Error {
  constructor(code, message) {
    super(message);
    this.name = 'HostError';
    this.code = code;
  }
}

/** Maps Chrome's native-messaging disconnect text to a stable error code. */
export function classifyDisconnect(message) {
  const text = String(message ?? '');
  if (/not found/i.test(text)) return new HostError('NO_HOST', 'The monitor helper app is not installed.');
  if (/forbidden/i.test(text)) return new HostError('HOST_FORBIDDEN', 'The monitor helper does not allow this extension ID.');
  if (/exited/i.test(text)) return new HostError('HOST_EXITED', 'The monitor helper stopped unexpectedly.');
  return new HostError('HOST_DISCONNECTED', text || 'Lost connection to the monitor helper.');
}

const SLOW_COMMANDS = new Set(['capabilities', 'getMany', 'detect']);

export class NativeClient {
  /**
   * @param {object} opts
   * @param {() => object} opts.connect          returns a Port-like object
   * @param {() => string|undefined} [opts.lastError] Chrome's runtime.lastError message after a disconnect
   * @param {number} [opts.timeoutMs]
   * @param {number} [opts.slowTimeoutMs]
   */
  constructor({ connect, lastError = () => undefined, timeoutMs = 10000, slowTimeoutMs = 45000, setTimer = (fn, ms) => setTimeout(fn, ms), clearTimer = (t) => clearTimeout(t) }) {
    this._connect = connect;
    this._lastError = lastError;
    this._timeoutMs = timeoutMs;
    this._slowTimeoutMs = slowTimeoutMs;
    this._setTimer = setTimer;
    this._clearTimer = clearTimer;
    this._port = null;
    this._queue = [];
    this._inflight = null;
    this._nextId = 1;
  }

  /**
   * Sends a command and resolves with the host's response object {id, ok, result|error}.
   * Rejects with HostError when the host cannot be reached.
   * @param {object} message
   * @param {{coalesceKey?: string}} [opts]
   */
  request(message, { coalesceKey } = {}) {
    return new Promise((resolve, reject) => {
      if (coalesceKey) {
        const queued = this._queue.find((q) => q.coalesceKey === coalesceKey);
        if (queued) {
          // Supersede the older pending write; its caller gets the newer result.
          queued.message = message;
          queued.waiters.push({ resolve, reject });
          return;
        }
      }
      this._queue.push({ message, coalesceKey, waiters: [{ resolve, reject }] });
      this._pump();
    });
  }

  /** request() that throws HostError when the host answers ok:false. */
  async call(message, opts) {
    const res = await this.request(message, opts);
    if (!res.ok) throw new HostError(res.error?.code ?? 'ERROR', res.error?.message ?? 'Monitor helper error');
    return res.result;
  }

  disconnect() {
    if (this._port) {
      const port = this._port;
      this._port = null;
      try {
        port.disconnect();
      } catch {
        /* already closed */
      }
    }
    this._failAll(new HostError('HOST_DISCONNECTED', 'Disconnected'));
  }

  get pending() {
    return this._queue.length + (this._inflight ? 1 : 0);
  }

  _ensurePort() {
    if (this._port) return this._port;
    const port = this._connect();
    port.onMessage.addListener((msg) => this._onMessage(port, msg));
    port.onDisconnect.addListener(() => this._onDisconnect(port));
    this._port = port;
    return port;
  }

  _pump() {
    if (this._inflight || this._queue.length === 0) return;
    const item = this._queue.shift();
    item.id = this._nextId++;
    this._inflight = item;
    const slow = SLOW_COMMANDS.has(item.message.cmd);
    item.timer = (0, this._setTimer)(() => this._onTimeout(item), slow ? this._slowTimeoutMs : this._timeoutMs);
    try {
      this._ensurePort().postMessage({ ...item.message, id: item.id });
    } catch (e) {
      this._port = null;
      this._finish(item, null, classifyDisconnect(e?.message));
    }
  }

  _finish(item, response, error) {
    if (this._inflight === item) this._inflight = null;
    if (item.timer) (0, this._clearTimer)(item.timer);
    for (const w of item.waiters) error ? w.reject(error) : w.resolve(response);
    this._pump();
  }

  _onMessage(port, msg) {
    if (port !== this._port) return;
    const item = this._inflight;
    if (!item || msg?.id !== item.id) return; // stale reply from a timed-out request
    this._finish(item, msg, null);
  }

  _onDisconnect(port) {
    if (port !== this._port) return;
    this._port = null;
    this._failAll(classifyDisconnect(this._lastError()));
  }

  _onTimeout(item) {
    if (this._inflight !== item) return;
    // The host state is unknown after a timeout; start a fresh process next time.
    const port = this._port;
    this._port = null;
    try {
      port?.disconnect();
    } catch {
      /* ignore */
    }
    this._finish(item, null, new HostError('TIMEOUT', 'The monitor did not answer in time.'));
  }

  _failAll(error) {
    const items = [...(this._inflight ? [this._inflight] : []), ...this._queue];
    this._inflight = null;
    this._queue = [];
    for (const item of items) {
      if (item.timer) (0, this._clearTimer)(item.timer);
      for (const w of item.waiters) w.reject(error);
    }
  }
}
