import test from 'node:test';
import assert from 'node:assert/strict';
import { buildControls, codesForGroups, describeCode, hex, parseCapabilities, parseHexList } from '../extension/lib/mccs.js';
import { REAL_CAPS } from './helpers/host-port.mjs';

// Values read from the real DELL U3425WE.
const REAL_VALUES = {
  0x10: { current: 60, max: 100 }, 0x12: { current: 75, max: 100 }, 0x14: { current: 5, max: 12 },
  0x16: { current: 100, max: 100 }, 0x18: { current: 100, max: 100 }, 0x1a: { current: 100, max: 100 },
  0x60: { current: 0x0f0f, max: 0x1919 }, 0x62: { current: 50, max: 100 }, 0x87: { current: 50, max: 100 },
  0xac: { current: 52128, max: 2 }, 0xae: { current: 12010, max: 65535 }, 0xb6: { current: 3, max: 3 },
  0xb2: { current: 1, max: 1 }, 0xc9: { current: 0x4102, max: 65535 }, 0xcc: { current: 2, max: 13 },
  0xd6: { current: 1, max: 5 }, 0xdc: { current: 0, max: 5 }, 0xdf: { current: 0x0201, max: 65535 },
  0xe9: { current: 0, max: 255 },
};

test('parses the real U3425WE capabilities string', () => {
  const caps = parseCapabilities(REAL_CAPS);
  assert.equal(caps.model, 'U3425WE');
  assert.equal(caps.type, 'LCD');
  assert.equal(caps.prot, 'monitor');
  assert.equal(caps.mccsVersion, '2.1');
  assert.deepEqual(caps.cmds, [0x01, 0x02, 0x03, 0x07, 0x0c, 0xe3, 0xf3]);
  assert.equal(caps.vcp.size, 44);
  assert.equal(caps.vcp.get(0x10), null);
  assert.deepEqual(caps.vcp.get(0x14), [0x01, 0x04, 0x05, 0x06, 0x08, 0x09, 0x0b, 0x0c]);
  assert.deepEqual(caps.vcp.get(0x60), [0x19, 0x0f, 0x11]);
  assert.deepEqual(caps.vcp.get(0xdc), [0x00, 0x03, 0x05]);
  assert.deepEqual(caps.vcp.get(0x66), [0x00, 0xf2], 'run-on "00F2" is split into bytes');
  assert.deepEqual(caps.vcp.get(0xd6), [0x01, 0x04, 0x05]);
  assert.ok(caps.vcp.has(0xfd));
});

test('tolerates sloppy capabilities strings', () => {
  assert.equal(parseCapabilities('').vcp.size, 0);
  assert.equal(parseCapabilities(null).vcp.size, 0);
  const noOuter = parseCapabilities('model(X1)vcp(10 12 14(05 08))');
  assert.equal(noOuter.model, 'X1');
  assert.deepEqual([...noOuter.vcp.keys()], [0x10, 0x12, 0x14]);
  const runOn = parseCapabilities('(vcp(101214(0508)60))');
  assert.deepEqual([...runOn.vcp.keys()], [0x10, 0x12, 0x14, 0x60]);
  assert.deepEqual(runOn.vcp.get(0x14), [0x05, 0x08]);
  const truncated = parseCapabilities('(prot(monitor)vcp(10 12 DC(00 05');
  assert.deepEqual([...truncated.vcp.keys()], [0x10, 0x12, 0xdc]);
  assert.deepEqual(truncated.vcp.get(0xdc), [0x00, 0x05]);
  const nul = parseCapabilities('(vcp(10))\0\0');
  assert.ok(nul.vcp.has(0x10));
  assert.deepEqual(parseHexList('1 0F'), [0x01, 0x0f]);
});

test('describes known, Dell-specific and unknown codes', () => {
  assert.equal(describeCode(0x10).name, 'Brightness');
  assert.equal(describeCode(0x60).guard, 'input');
  const e9 = describeCode(0xe9, { vendor: 'DEL' });
  assert.equal(e9.kind, 'raw');
  assert.equal(e9.group, 'advanced');
  assert.match(e9.name, /Dell code 0xE9/);
  assert.match(e9.hint, /PIP\/PBP/);
  const unknown = describeCode(0x67, { vendor: 'DEL' });
  assert.equal(unknown.kind, 'raw');
  assert.match(unknown.name, /Unknown code 0x67/);
  assert.equal(describeCode(0xf1, { vendor: 'SAM' }).name, 'Manufacturer code 0xF1');
  assert.equal(hex(5), '0x05');
  assert.equal(hex(0x4102, 4), '0x4102');
});

test('builds controls only for what the monitor reports', () => {
  const caps = parseCapabilities(REAL_CAPS);
  const controls = buildControls(caps, REAL_VALUES, { vendor: 'DEL' });
  const by = Object.fromEntries(controls.map((c) => [c.code, c]));

  assert.ok(!by[0x02] && !by[0x52] && !by[0xc6], 'housekeeping codes are hidden');
  assert.equal(by[0x10].kind, 'range');
  assert.equal(by[0x10].current, 60);
  assert.equal(by[0x10].max, 100);
  assert.deepEqual(by[0xdc].options.map((o) => o.label), ['Standard', 'Movie', 'Game']);
  assert.deepEqual(by[0x14].options.map((o) => o.label), ['sRGB', '5000K', '6500K', '7500K', '9300K', '10000K', 'User 1', 'User 2']);
  assert.equal(by[0x60].current, 0x0f, 'input value keeps only the low byte');
  assert.deepEqual(by[0x60].options.map((o) => o.label), ['USB-C / Thunderbolt', 'DisplayPort 1', 'HDMI 1']);
  assert.equal(by[0xae].text, '120.10 Hz');
  assert.equal(by[0xac].text, '183.2 kHz');
  assert.equal(by[0xdf].text, '2.1');
  assert.equal(by[0xb6].text, 'LCD (active matrix)');
  assert.equal(by[0xc9].text, '41.02');
  assert.equal(by[0x04].kind, 'action');
  assert.equal(by[0xe9].kind, 'raw');
  assert.deepEqual(by[0xe9].options.map((o) => o.value), [0x00, 0x01, 0x02, 0x21, 0x22, 0x24, 0x2b, 0x2c]);
  assert.equal(by[0x67].loaded, false);

  const picture = controls.filter((c) => c.group === 'picture').map((c) => c.code);
  assert.deepEqual(picture, [0xdc, 0x14, 0x10, 0x12, 0x87], 'picture controls in a sensible order');
});

test('adds an unlisted current value so the select shows the truth', () => {
  const caps = parseCapabilities('(vcp(14(05 08)))');
  const [preset] = buildControls(caps, { 0x14: { current: 0x0c, max: 12 } });
  assert.deepEqual(preset.options.at(-1), { value: 0x0c, label: 'User 2', unlisted: true });
});

test('marks controls whose read failed', () => {
  const caps = parseCapabilities('(vcp(10))');
  const [b] = buildControls(caps, { 0x10: { error: 'CHECKSUM' } });
  assert.equal(b.loaded, false);
  assert.equal(b.error, 'CHECKSUM');
});

test('selects codes per UI group', () => {
  const caps = parseCapabilities(REAL_CAPS);
  assert.deepEqual(codesForGroups(caps, ['picture']).sort((a, b) => a - b), [0x10, 0x12, 0x14, 0x87, 0xdc]);
  assert.ok(!codesForGroups(caps, ['maintenance']).length, 'action codes are never read');
  assert.ok(codesForGroups(caps, ['advanced'], { vendor: 'DEL' }).includes(0xe9));
});
