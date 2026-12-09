// Hardware test against the REAL connected monitor (not part of `make test`).
// Applies every built-in mode with the extension's own planner, verifies each value by reading it back,
// then restores the original picture. Run: make hardware-test
import { hostSession, killAllHosts } from './helpers/host-port.mjs';
import { hex, parseCapabilities } from '../extension/lib/mccs.js';
import { CODES, MODES, monitorContext, planMode, planRestore } from '../extension/lib/modes.js';
import { runWrites } from '../extension/lib/actions.js';

const s = hostSession([]); // no --mock: real hardware
const call = async (m) => {
  const r = await s.send(m);
  if (!r.ok) throw Object.assign(new Error(r.error.message), { code: r.error.code });
  return r.result;
};
const read = async (codes) => {
  const { values } = await call({ cmd: 'getMany', codes });
  return Object.fromEntries(codes.map((c) => [c, values[c]?.current]));
};

let failures = 0;
const check = (ok, text) => {
  if (!ok) failures++;
  console.log(`${ok ? '  ✔' : '  ✖'} ${text}`);
};

try {
  const { displays } = await call({ cmd: 'detect' });
  const display = displays.find((d) => d.ddc);
  if (!display) throw new Error('No DDC-capable monitor connected');
  console.log(`Monitor: ${display.name} (${display.key})`);

  let t = Date.now();
  const caps = parseCapabilities((await call({ cmd: 'capabilities', display: display.key })).raw);
  console.log(`Capabilities: model ${caps.model}, ${caps.vcp.size} codes, read in ${Date.now() - t} ms`);

  const keyCodes = [CODES.DISPLAY_MODE, CODES.COLOR_PRESET, CODES.BRIGHTNESS, CODES.CONTRAST, CODES.SHARPNESS];
  const { values: maxima } = await call({ cmd: 'getMany', codes: keyCodes });
  const original = await read(keyCodes);
  console.log('Original:', Object.entries(original).map(([c, v]) => `${hex(Number(c))}=${v}`).join(' '));
  const ctx = monitorContext(caps, maxima);

  for (const mode of MODES) {
    for (const variant of ['day', 'night']) {
      const plan = planMode(mode.variants[variant], ctx);
      t = Date.now();
      const out = await runWrites(call, display.key, plan.writes);
      const ms = Date.now() - t;
      const now = await read(keyCodes);
      const mismatched = plan.writes.filter((w) => now[w.code] !== w.value && !(w.implicit && mode.variants[variant].colorPreset));
      check(out.ok && mismatched.length === 0,
        `${mode.name} · ${variant}: ${plan.writes.filter((w) => !w.implicit).map((w) => w.label).join(', ')} (${ms} ms)` +
          (mismatched.length ? ` — mismatched ${mismatched.map((w) => `${w.label} reads ${now[w.code]}`).join(', ')}` : ''));
    }
  }

  console.log('Dell linked preset behaviour:');
  await call({ cmd: 'set', code: CODES.COLOR_PRESET, value: 0x05, verify: true });
  await call({ cmd: 'set', code: CODES.DISPLAY_MODE, value: 0x05, verify: true });
  const inGame = await read([CODES.DISPLAY_MODE, CODES.COLOR_PRESET]);
  check(inGame[CODES.COLOR_PRESET] === 0x0c, `Game mode → colour preset reads ${hex(inGame[CODES.COLOR_PRESET])} (expected 0x0C)`);
  await call({ cmd: 'set', code: CODES.DISPLAY_MODE, value: 0x00, verify: true });
  const back = await read([CODES.DISPLAY_MODE, CODES.COLOR_PRESET]);
  console.log(`    info: Standard after Game → colour preset reads ${hex(back[CODES.COLOR_PRESET])}`);

  console.log('Restoring original picture:');
  const restore = await runWrites(call, display.key, planRestore(original, ctx).writes);
  const final = await read(keyCodes);
  const same = keyCodes.every((c) => final[c] === original[c] || (c === CODES.COLOR_PRESET && original[CODES.DISPLAY_MODE] !== 0));
  check(restore.ok && same, `restored: ${Object.entries(final).map(([c, v]) => `${hex(Number(c))}=${v}`).join(' ')}`);
} catch (e) {
  failures++;
  console.error('Hardware test aborted:', e.message);
} finally {
  s.close();
  killAllHosts();
}
console.log(failures ? `\n${failures} check(s) failed` : '\nAll hardware checks passed');
process.exitCode = failures ? 1 : 0;
