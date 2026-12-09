import test from 'node:test';
import assert from 'node:assert/strict';
import { parseCapabilities } from '../extension/lib/mccs.js';
import { codesTouched, customModeCodes, findMode, MODES, monitorContext, planMode, planRestore, resolveColorPreset, skipUnchanged, summarize } from '../extension/lib/modes.js';
import { REAL_CAPS } from './helpers/host-port.mjs';

const dell = monitorContext(parseCapabilities(REAL_CAPS));
const pairs = (plan) => plan.writes.map((w) => [w.code, w.value]);
const spec = (id, v) => findMode(id).variants[v];

test('coding night leaves Movie/Game first, then sets warm white and dims', () => {
  const plan = planMode(spec('coding', 'night'), dell);
  assert.deepEqual(pairs(plan), [[0xdc, 0x00], [0x14, 0x04], [0x10, 25], [0x12, 75], [0x87, 50]]);
  assert.equal(plan.writes[0].implicit, true);
  assert.deepEqual(plan.skipped, []);
});

test('gaming uses the monitor Game mode and never touches the colour preset', () => {
  const plan = planMode(spec('gaming', 'day'), dell);
  assert.deepEqual(pairs(plan), [[0xdc, 0x05], [0x10, 85], [0x12, 75], [0x87, 50]]);
});

test('movie night uses Movie mode, dimmed', () => {
  assert.deepEqual(pairs(planMode(spec('movie', 'night'), dell)).slice(0, 2), [[0xdc, 0x03], [0x10, 30]]);
});

test('design uses sRGB; reading night uses the warmest preset available', () => {
  assert.deepEqual(pairs(planMode(spec('design', 'day'), dell)).slice(0, 2), [[0xdc, 0x00], [0x14, 0x01]]);
  // the Dell lists 5000K as its warmest temperature
  assert.deepEqual(pairs(planMode(spec('reading', 'night'), dell)).slice(0, 3), [[0xdc, 0x00], [0x14, 0x04], [0x10, 15]]);
});

test('every built-in mode plans cleanly on the Dell', () => {
  for (const mode of MODES) {
    for (const v of ['day', 'night']) {
      const plan = planMode(mode.variants[v], dell);
      assert.deepEqual(plan.skipped, [], `${mode.id} ${v}`);
      assert.ok(plan.writes.some((w) => w.code === 0x10), `${mode.id} ${v} sets brightness`);
      assert.ok(plan.writes[0].code === 0xdc, 'preset first');
    }
  }
});

test('adapts to a monitor without display modes', () => {
  const ctx = monitorContext(parseCapabilities('(vcp(10 12 14(05 08 0B)))'));
  const movie = planMode(spec('movie', 'day'), ctx);
  assert.deepEqual(pairs(movie), [[0x10, 70], [0x12, 75]]);
  assert.deepEqual(movie.skipped.map((s) => s.setting), ['displayMode', 'sharpness']);
  const coding = planMode(spec('coding', 'night'), ctx);
  assert.deepEqual(pairs(coding)[0], [0x14, 0x05], '5000K missing: nearest is 6500K');
});

test('reports everything as skipped on a monitor with no picture controls', () => {
  const ctx = monitorContext(parseCapabilities('(vcp(60(0F 11)))'));
  const plan = planMode(spec('coding', 'day'), ctx);
  assert.equal(plan.writes.length, 0);
  assert.equal(plan.skipped.length, 4);
});

test('scales percentages to the monitor maximum', () => {
  const ctx = monitorContext(parseCapabilities('(vcp(10 12))'), { 0x10: { current: 10, max: 50 }, 0x12: { current: 0, max: 255 } });
  assert.deepEqual(pairs(planMode({ brightness: 60, contrast: 75 }, ctx)), [[0x10, 30], [0x12, 191]]);
});

test('resolves colour presets to the nearest supported one', () => {
  assert.equal(resolveColorPreset('sRGB', [0x01, 0x05]), 0x01);
  assert.equal(resolveColorPreset('sRGB', [0x04, 0x05, 0x08]), 0x05, 'no sRGB: 6500K');
  assert.equal(resolveColorPreset('5000K', [0x05, 0x08]), 0x05);
  assert.equal(resolveColorPreset('warmest', [0x08, 0x06, 0x05]), 0x05);
  assert.equal(resolveColorPreset('5750K', [0x04, 0x05]), 0x04, 'tie: warmer wins');
  assert.equal(resolveColorPreset('6500K', null), 0x05, 'unknown list: standard presets');
  assert.equal(resolveColorPreset('6500K', [0x0b, 0x0c]), null);
});

test('undo restores the display mode without breaking it with a stale colour preset', () => {
  // In Movie mode the Dell reports colour preset 0x0C; writing it back would leave Movie mode.
  assert.deepEqual(pairs(planRestore({ 0xdc: 3, 0x14: 12, 0x10: 60 }, dell)), [[0xdc, 3], [0x10, 60]]);
  assert.deepEqual(pairs(planRestore({ 0x10: 60, 0x14: 5, 0xdc: 0, 0x12: 75 }, dell)), [[0xdc, 0], [0x14, 5], [0x10, 60], [0x12, 75]]);
  assert.deepEqual(pairs(planRestore({ 0x10: 40, 0x99: 1 }, dell)), [[0x10, 40]], 'unsupported codes dropped');
});

test('summaries describe what a mode does on this monitor', () => {
  assert.equal(summarize(spec('coding', 'day'), dell), '6500K · 60% brightness');
  assert.equal(summarize(spec('gaming', 'night'), dell), 'Game · 45% brightness');
  assert.equal(summarize(spec('design', 'day'), dell), 'sRGB · 40% brightness');
});

test('skips writes that would not change anything', () => {
  const plan = planMode(spec('coding', 'day'), dell);
  const current = { 0xdc: 0, 0x14: 5, 0x10: 30, 0x12: 75, 0x87: 50 };
  assert.deepEqual(skipUnchanged(plan.writes, current).map((w) => [w.code, w.value]), [[0x10, 60]]);
  // In Game mode the preset reads 0x0C, so leaving Game mode and setting 6500K are both kept.
  const fromGame = { 0xdc: 5, 0x14: 0x0c, 0x10: 85, 0x12: 75, 0x87: 50 };
  assert.deepEqual(skipUnchanged(plan.writes, fromGame).map((w) => w.code), [0xdc, 0x14, 0x10]);
});

test('snapshots and custom modes capture the right codes', () => {
  assert.deepEqual(codesTouched(planMode(spec('coding', 'day'), dell)), [0xdc, 0x14, 0x10, 0x12, 0x87]);
  assert.deepEqual(customModeCodes(dell, 0x05), [0xdc, 0x14, 0x10, 0x12, 0x87]);
  assert.deepEqual(customModeCodes(dell, 0x0b), [0xdc, 0x14, 0x10, 0x12, 0x87, 0x16, 0x18, 0x1a], 'user colour keeps RGB gains');
  assert.equal(findMode('nope'), null);
  assert.equal(findMode('c1', [{ id: 'c1', custom: true }]).custom, true);
});
