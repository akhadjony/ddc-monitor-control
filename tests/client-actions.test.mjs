import test from 'node:test';
import assert from 'node:assert/strict';
import { classifyDisconnect, HostError, NativeClient } from '../extension/lib/native-client.js';
import { runWrites, takeSnapshot } from '../extension/lib/actions.js';

/** A Port that records posts and lets the test answer or disconnect. */
function fakePort() {
  const msgL = [];
  const discL = [];
  const port = {
    posted: [],
    disconnected: false,
    postMessage: (m) => port.posted.push(m),
    onMessage: { addListener: (f) => msgL.push(f) },
    onDisconnect: { addListener: (f) => discL.push(f) },
    disconnect: () => (port.disconnected = true),
    reply: (msg) => msgL.forEach((f) => f(msg)),
    drop: () => discL.forEach((f) => f()),
  };
  return port;
}

const tick = () => new Promise((r) => setImmediate(r));

function makeClient(opts = {}) {
  const ports = [];
  let lastError;
  const client = new NativeClient({
    connect: () => {
      const p = fakePort();
      ports.push(p);
      return p;
    },
    lastError: () => lastError,
    ...opts,
  });
  return { client, ports, setLastError: (e) => (lastError = e) };
}

test('sends one request at a time and matches replies by id', async () => {
  const { client, ports } = makeClient();
  const a = client.request({ cmd: 'get', code: 16 });
  const b = client.request({ cmd: 'get', code: 18 });
  assert.equal(ports[0].posted.length, 1, 'second request waits for the first');
  ports[0].reply({ id: 999, ok: true }); // stale/unknown id is ignored
  ports[0].reply({ id: ports[0].posted[0].id, ok: true, result: { current: 60 } });
  assert.deepEqual((await a).result, { current: 60 });
  await tick();
  assert.equal(ports[0].posted.length, 2);
  assert.equal(ports[0].posted[1].code, 18);
  ports[0].reply({ id: ports[0].posted[1].id, ok: false, error: { code: 'UNSUPPORTED', message: 'nope' } });
  assert.equal((await b).ok, false);
});

test('coalesces queued writes to the same control', async () => {
  const { client, ports } = makeClient();
  const first = client.request({ cmd: 'set', code: 16, value: 10 }, { coalesceKey: 'd:16' });
  const second = client.request({ cmd: 'set', code: 16, value: 20 }, { coalesceKey: 'd:16' });
  const third = client.request({ cmd: 'set', code: 16, value: 30 }, { coalesceKey: 'd:16' });
  assert.equal(ports[0].posted.length, 1);
  ports[0].reply({ id: ports[0].posted[0].id, ok: true, result: { value: 10 } });
  await first;
  await tick();
  assert.equal(ports[0].posted.length, 2, 'two queued writes collapsed into one');
  assert.equal(ports[0].posted[1].value, 30);
  ports[0].reply({ id: ports[0].posted[1].id, ok: true, result: { value: 30 } });
  assert.equal((await second).result.value, 30);
  assert.equal((await third).result.value, 30);
});

test('maps a missing helper to NO_HOST and reconnects on the next request', async () => {
  const { client, ports, setLastError } = makeClient();
  const p = client.request({ cmd: 'detect' });
  setLastError('Specified native messaging host not found.');
  ports[0].drop();
  await assert.rejects(p, (e) => e instanceof HostError && e.code === 'NO_HOST');
  const again = client.request({ cmd: 'ping' });
  assert.equal(ports.length, 2, 'fresh port');
  ports[1].reply({ id: ports[1].posted[0].id, ok: true, result: {} });
  assert.equal((await again).ok, true);
});

test('times out, drops the port and keeps serving later requests', async () => {
  const timers = [];
  const { client, ports } = makeClient({ setTimer: (fn) => (timers.push(fn), timers.length), clearTimer: () => {} });
  const p = client.request({ cmd: 'get', code: 16 });
  const q = client.request({ cmd: 'get', code: 18 });
  timers[0]();
  await assert.rejects(p, (e) => e.code === 'TIMEOUT');
  assert.equal(ports[0].disconnected, true);
  await tick();
  assert.equal(ports.length, 2, 'queued request goes to a new process');
  ports[1].reply({ id: ports[1].posted[0].id, ok: true, result: { current: 1 } });
  assert.equal((await q).ok, true);
});

test('call() turns ok:false into a HostError', async () => {
  const { client, ports } = makeClient();
  const p = client.call({ cmd: 'get', code: 1 });
  ports[0].reply({ id: ports[0].posted[0].id, ok: false, error: { code: 'NO_DISPLAY', message: 'gone' } });
  await assert.rejects(p, (e) => e.code === 'NO_DISPLAY' && e.message === 'gone');
});

test('classifies Chrome disconnect messages', () => {
  assert.equal(classifyDisconnect('Access to the specified native messaging host is forbidden.').code, 'HOST_FORBIDDEN');
  assert.equal(classifyDisconnect('Native host has exited.').code, 'HOST_EXITED');
  assert.equal(classifyDisconnect(undefined).code, 'HOST_DISCONNECTED');
});

test('runWrites verifies each write and reports refusals', async () => {
  const sent = [];
  const call = async (m) => {
    sent.push(m);
    if (m.code === 0x12) return { verified: false, readback: { current: 50 } };
    if (m.code === 0x87) throw new HostError('IO', 'bus error');
    return { verified: true, readback: { current: m.value } };
  };
  const writes = [
    { code: 0x10, value: 30, label: 'Brightness', settleMs: 5 },
    { code: 0x12, value: 75, label: 'Contrast' },
    { code: 0x87, value: 50, label: 'Sharpness' },
  ];
  const slept = [];
  const out = await runWrites(call, 'K', writes, { sleep: async (ms) => slept.push(ms) });
  assert.equal(out.ok, false);
  assert.deepEqual(out.failed.map((f) => f.label), ['Contrast', 'Sharpness']);
  assert.equal(out.results[1].actual, 50);
  assert.ok(sent.every((m) => m.verify === true && m.display === 'K'));
  assert.deepEqual(slept, [5]);
});

test('runWrites stops when the helper is gone', async () => {
  const call = async () => {
    throw new HostError('NO_HOST', 'missing');
  };
  const out = await runWrites(call, 'K', [{ code: 1, value: 1 }, { code: 2, value: 2 }], { sleep: async () => {} });
  assert.equal(out.results.length, 1);
  assert.equal(out.ok, false);
});

test('takeSnapshot keeps only values that were read', async () => {
  const call = async () => ({ values: { 16: { current: 60, max: 100 }, 18: { error: 'CHECKSUM' } } });
  assert.deepEqual(await takeSnapshot(call, 'K', [16, 18]), { 16: 60 });
  assert.deepEqual(await takeSnapshot(call, 'K', []), {});
});

test('default timers work where setTimeout must not be called as a method (Chrome service worker)', async () => {
  // Browsers throw "Illegal invocation" when setTimeout/clearTimeout run with a foreign `this`;
  // Node does not, so emulate the browser rule for the duration of this test.
  const realSet = globalThis.setTimeout;
  const realClear = globalThis.clearTimeout;
  const strict = (real) =>
    function (...args) {
      if (this !== undefined && this !== globalThis) throw new TypeError('Illegal invocation');
      return real(...args);
    };
  globalThis.setTimeout = strict(realSet);
  globalThis.clearTimeout = strict(realClear);
  try {
    const { client, ports } = makeClient({ setTimer: undefined, clearTimer: undefined });
    const pending = client.request({ cmd: 'detect' });
    await tick();
    assert.equal(ports[0].posted.length, 1, 'request was sent without throwing');
    ports[0].reply({ id: ports[0].posted[0].id, ok: true, result: { displays: [] } });
    assert.deepEqual((await pending).result, { displays: [] });
  } finally {
    globalThis.setTimeout = realSet;
    globalThis.clearTimeout = realClear;
  }
});
