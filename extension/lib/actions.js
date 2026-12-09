// Runs planned writes against the monitor and captures snapshots for Undo.
// `call(message)` resolves with the host result or throws a HostError.

export const defaultSleep = (ms) => new Promise((r) => setTimeout(r, ms));

/** Reads the current values of `codes`; returns { [code]: current } for those that answered. */
export async function takeSnapshot(call, display, codes) {
  if (!codes.length) return {};
  const { values } = await call({ cmd: 'getMany', display, codes });
  const snap = {};
  for (const code of codes) {
    const v = values[String(code)];
    if (v && typeof v.current === 'number') snap[code] = v.current;
  }
  return snap;
}

/**
 * Applies writes in order, verifying each one. Never throws for a single failed write;
 * the result lists what happened so the UI can report settings the monitor refused.
 */
export async function runWrites(call, display, writes, { sleep = defaultSleep, onStep } = {}) {
  const results = [];
  for (let i = 0; i < writes.length; i++) {
    const w = writes[i];
    let entry;
    try {
      const r = await call({ cmd: 'set', display, code: w.code, value: w.value, verify: true });
      entry = { ...w, ok: true, verified: r.verified !== false, actual: r.readback?.current ?? null };
    } catch (e) {
      entry = { ...w, ok: false, verified: false, error: e.code ?? 'ERROR', message: e.message };
      if (e.code === 'NO_HOST' || e.code === 'HOST_FORBIDDEN') {
        results.push(entry);
        break; // nothing else can succeed
      }
    }
    results.push(entry);
    onStep?.(entry, i, writes.length);
    if (w.settleMs) await sleep(w.settleMs);
  }
  const failed = results.filter((r) => !r.ok || !r.verified);
  return { results, failed, ok: failed.length === 0 && results.length === writes.length };
}
