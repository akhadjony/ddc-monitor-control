// Drives the real ddc-host binary over native-messaging framing, with its simulated monitors.
import test, { after } from 'node:test';
import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import { frame, HOST_BIN, hostSession, killAllHosts, REAL_CAPS, requireHost } from './helpers/host-port.mjs';
import { parseCapabilities } from '../extension/lib/mccs.js';
import { findMode, monitorContext, planMode } from '../extension/lib/modes.js';

requireHost();
after(killAllHosts);

test('detects the simulated Dell and reports DDC support', async () => {
  const s = hostSession(['--mock']);
  const r = await s.send({ cmd: 'detect' });
  assert.equal(r.ok, true);
  assert.equal(r.id, 1);
  assert.equal(r.result.mock, true);
  assert.equal(r.result.displays.length, 1);
  const d = r.result.displays[0];
  assert.equal(d.name, 'DELL U3425WE');
  assert.equal(d.vendor, 'DEL');
  assert.equal(d.ddc, true);
  s.close();
});

test('reads capabilities, values, and writes with verification', async () => {
  const s = hostSession(['--mock']);
  const caps = await s.send({ cmd: 'capabilities' });
  assert.equal(caps.result.raw, REAL_CAPS);
  assert.equal(caps.result.cached, false);
  assert.equal((await s.send({ cmd: 'capabilities' })).result.cached, true);

  const many = await s.send({ cmd: 'getMany', codes: [0x10, 0x60, 0x99] });
  assert.deepEqual(many.result.values['16'], { code: 16, current: 60, max: 100, type: 0 });
  assert.equal(many.result.values['96'].current, 0x0f0f);
  assert.deepEqual(many.result.values['153'], { error: 'UNSUPPORTED' });

  const set = await s.send({ cmd: 'set', code: 0x10, value: 33, verify: true });
  assert.equal(set.result.verified, true);
  assert.equal(set.result.readback.current, 33);
  assert.equal((await s.send({ cmd: 'get', code: 0x10 })).result.current, 33);

  const ro = await s.send({ cmd: 'set', code: 0xdf, value: 1, verify: true });
  assert.equal(ro.result.verified, false, 'read-only code does not change');
  s.close();
});

test('rejects bad requests without dropping the connection', async () => {
  const s = hostSession(['--mock']);
  assert.equal((await s.send({ cmd: 'get', code: 300 })).error.code, 'BAD_ARGUMENT');
  assert.equal((await s.send({ cmd: 'set', code: 16, value: -1 })).error.code, 'BAD_ARGUMENT');
  assert.equal((await s.send({ cmd: 'getMany', codes: 'x' })).error.code, 'BAD_ARGUMENT');
  assert.equal((await s.send({ cmd: 'launch' })).error.code, 'UNKNOWN_COMMAND');
  assert.equal((await s.send({})).error.code, 'BAD_ARGUMENT');
  assert.equal((await s.raw(frame('not json'))).error.code, 'BAD_MESSAGE');
  assert.equal((await s.send({ cmd: 'get', code: 16, display: 'NOPE' })).error.code, 'NO_DISPLAY');
  assert.equal((await s.send({ cmd: 'ping' })).ok, true, 'still alive');
  s.close();
});

test('closes cleanly on an oversized frame', async () => {
  const s = hostSession(['--mock']);
  const head = Buffer.alloc(4);
  head.writeUInt32LE(10 * 1024 * 1024);
  const exited = new Promise((resolve) => s.port.proc.once('exit', resolve));
  const r = await s.raw(head);
  assert.equal(r.error.code, 'BAD_MESSAGE');
  assert.equal(await exited, 1);
});

test('a monitor without DDC/CI is detected as unsupported', async () => {
  const s = hostSession(['--mock=noddc']);
  const r = await s.send({ cmd: 'detect' });
  assert.equal(r.result.displays[0].ddc, false);
  const g = await s.send({ cmd: 'get', code: 0x10 });
  assert.equal(g.ok, false);
  assert.notEqual(g.error.code, 'UNSUPPORTED');
  s.close();
});

test('no external display', async () => {
  const s = hostSession(['--mock=none']);
  assert.deepEqual((await s.send({ cmd: 'detect' })).result.displays, []);
  assert.equal((await s.send({ cmd: 'get', code: 16 })).error.code, 'NO_DISPLAY');
  s.close();
});

test('end to end: plan a mode from the caps and apply it through the helper', async () => {
  const s = hostSession(['--mock']);
  const caps = parseCapabilities((await s.send({ cmd: 'capabilities' })).result.raw);
  const values = (await s.send({ cmd: 'getMany', codes: [0x10, 0x12, 0x87] })).result.values;
  const plan = planMode(findMode('movie').variants.night, monitorContext(caps, values));
  for (const w of plan.writes) {
    const r = await s.send({ cmd: 'set', code: w.code, value: w.value, verify: true });
    assert.equal(r.result.verified, true, w.label);
  }
  const after = (await s.send({ cmd: 'getMany', codes: [0xdc, 0x10] })).result.values;
  assert.equal(after['220'].current, 3);
  assert.equal(after['16'].current, 30);
  s.close();
});

test('CLI mode works for manual testing', () => {
  const r = spawnSync(HOST_BIN, ['--mock', '--cli', 'get', '10', 'DC'], { encoding: 'utf8' });
  assert.equal(r.status, 0);
  const out = JSON.parse(r.stdout);
  assert.equal(out.result.values['16'].current, 60);
  assert.equal(out.result.values['220'].current, 0);
  const bad = spawnSync(HOST_BIN, ['--mock', '--cli', 'get', 'zz'], { encoding: 'utf8' });
  assert.equal(bad.status, 2);
});
