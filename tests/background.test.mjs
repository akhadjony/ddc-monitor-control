// Runs the real extension service worker against a fake chrome.* API wired to the real
// ddc-host binary (simulated monitors). Covers detection states, modes, undo, custom modes, auto switching.
import test, { after } from 'node:test';
import assert from 'node:assert/strict';
import { hostPort, killAllHosts, REAL_CAPS, requireHost } from './helpers/host-port.mjs';

requireHost();
after(killAllHosts);

let instance = 0;

async function loadBackground({ hostArgs = ['--mock'], missingHost = false } = {}) {
  const listeners = { message: [], alarm: [] };
  const storage = {};
  const chrome = {
    runtime: {
      id: 'ext-test',
      lastError: undefined,
      connectNative(name) {
        assert.equal(name, 'com.ddc_monitor_control.host');
        if (!missingHost) return hostPort(hostArgs);
        const disc = [];
        return {
          postMessage() {
            setTimeout(() => {
              chrome.runtime.lastError = { message: 'Specified native messaging host not found.' };
              disc.forEach((f) => f());
              chrome.runtime.lastError = undefined;
            }, 0);
          },
          onMessage: { addListener() {} },
          onDisconnect: { addListener: (f) => disc.push(f) },
          disconnect() {},
        };
      },
      onMessage: { addListener: (f) => listeners.message.push(f) },
      onInstalled: { addListener() {} },
      onStartup: { addListener() {} },
    },
    storage: {
      local: {
        async get(keys) {
          const list = keys == null ? Object.keys(storage) : Array.isArray(keys) ? keys : [keys];
          const out = {};
          for (const k of list) if (k in storage) out[k] = structuredClone(storage[k]);
          return out;
        },
        async set(obj) {
          for (const [k, v] of Object.entries(obj)) storage[k] = structuredClone(v);
        },
      },
    },
    alarms: { get: (name, cb) => cb(undefined), create() {}, onAlarm: { addListener: (f) => listeners.alarm.push(f) } },
  };
  globalThis.chrome = chrome;
  await import(`../extension/background.js?instance=${++instance}`);
  const send = (msg, senderId = 'ext-test') =>
    new Promise((resolve) => listeners.message[0](msg, { id: senderId }, resolve));
  const ask = async (type, payload = {}) => {
    const r = await send({ type, ...payload });
    if (!r.ok) throw Object.assign(new Error(r.error.message), { code: r.error.code });
    return r.result;
  };
  const read = async (displayKey, codes) => {
    const { values } = await ask('getValues', { displayKey, codes });
    return Object.fromEntries(Object.entries(values).map(([k, v]) => [Number(k), v.current]));
  };
  return { chrome, storage, ask, read, listeners };
}

const hhmm = (d) => `${String(d.getHours()).padStart(2, '0')}:${String(d.getMinutes()).padStart(2, '0')}`;

test('missing helper → no-host state', async () => {
  const bg = await loadBackground({ missingHost: true });
  const s = await bg.ask('getState');
  assert.equal(s.status, 'no-host');
  assert.equal(s.error.code, 'NO_HOST');
});

test('no monitor → no-display state', async () => {
  const bg = await loadBackground({ hostArgs: ['--mock=none'] });
  assert.equal((await bg.ask('getState')).status, 'no-display');
});

test('monitor without DDC/CI → no-ddc state', async () => {
  const bg = await loadBackground({ hostArgs: ['--mock=noddc'] });
  const s = await bg.ask('getState');
  assert.equal(s.status, 'no-ddc');
  assert.equal(s.display.name, 'Generic HDMI TV');
});

test('full flow on the simulated Dell: modes, undo, custom modes', async () => {
  const bg = await loadBackground();
  const s = await bg.ask('getState');
  assert.equal(s.status, 'ok');
  assert.equal(s.display.name, 'DELL U3425WE');
  assert.equal(s.capsRaw, REAL_CAPS);
  assert.equal(s.canUndo, false);
  assert.equal(s.active, null);
  const key = s.display.key;
  assert.ok(bg.storage.capsCache[key], 'capabilities cached');

  const coding = await bg.ask('applyMode', { displayKey: key, modeId: 'coding', variant: 'night' });
  assert.equal(coding.ok, true, JSON.stringify(coding.failed));
  assert.deepEqual(await bg.read(key, [0xdc, 0x14, 0x10, 0x12, 0x87]), { 0xdc: 0, 0x14: 4, 0x10: 25, 0x12: 75, 0x87: 50 });

  const gaming = await bg.ask('applyMode', { displayKey: key, modeId: 'gaming', variant: 'day' });
  assert.equal(gaming.ok, true);
  assert.deepEqual(await bg.read(key, [0xdc, 0x14, 0x10]), { 0xdc: 5, 0x14: 0x0c, 0x10: 85 }, 'Game mode owns the preset');
  assert.equal((await bg.ask('getState')).status, 'ok', 're-detecting does not reset the monitor');
  assert.equal((await bg.read(key, [0xdc]))[0xdc], 5);
  const mid = await bg.ask('getState');
  assert.equal(mid.canUndo, true);
  assert.deepEqual([mid.active.modeId, mid.active.variant], ['gaming', 'day']);

  await bg.ask('undo', { displayKey: key });
  assert.deepEqual(await bg.read(key, [0xdc, 0x14, 0x10]), { 0xdc: 0, 0x14: 4, 0x10: 25 }, 'back to coding night');
  const afterUndo = await bg.ask('getState');
  assert.equal(afterUndo.canUndo, false);
  assert.equal(afterUndo.active, null);
  await assert.rejects(bg.ask('undo', { displayKey: key }), (e) => e.code === 'NOTHING_TO_UNDO');

  const set = await bg.ask('setValue', { displayKey: key, code: 0x10, value: 42, verify: true });
  assert.equal(set.readback.current, 42);
  const custom = await bg.ask('saveCustomMode', { displayKey: key, name: '  Evening  ' });
  assert.equal(custom.name, 'Evening');
  assert.deepEqual(custom.values, { 0xdc: 0, 0x14: 4, 0x10: 42, 0x12: 75, 0x87: 50 });
  await bg.ask('setValue', { displayKey: key, code: 0x10, value: 90, verify: true });
  const applied = await bg.ask('applyMode', { displayKey: key, modeId: custom.id, variant: null });
  assert.equal(applied.ok, true);
  assert.equal((await bg.read(key, [0x10]))[0x10], 42);
  await bg.ask('deleteCustomMode', { id: custom.id });
  assert.deepEqual((await bg.ask('getState')).customModes, []);
  await assert.rejects(bg.ask('saveCustomMode', { displayKey: key, name: '   ' }), /name/);
  await assert.rejects(bg.ask('applyMode', { displayKey: key, modeId: 'nope', variant: 'day' }), /Unknown mode/);
});

test('ignores messages from other extensions', async () => {
  const bg = await loadBackground();
  const keepOpen = bg.listeners.message[0]({ type: 'getState' }, { id: 'someone-else' }, () => assert.fail('must not answer'));
  assert.equal(keepOpen, false);
});

test('auto day/night follows the schedule but respects a manual choice', async () => {
  const bg = await loadBackground();
  const { display } = await bg.ask('getState');
  const key = display.key;
  await bg.ask('applyMode', { displayKey: key, modeId: 'coding', variant: 'day' });
  assert.equal((await bg.read(key, [0x10]))[0x10], 60);

  // A schedule where "now" is night.
  const now = new Date();
  const auto = { enabled: true, dayStart: hhmm(new Date(now.getTime() + 3600e3)), nightStart: hhmm(new Date(now.getTime() - 3600e3)) };
  await bg.ask('saveSettings', { patch: { auto } });
  let s = await bg.ask('getState');
  assert.equal(s.active.variant, 'night', 'switched to night immediately');
  assert.equal(s.active.source, 'auto');
  assert.deepEqual(await bg.read(key, [0x14, 0x10]), { 0x14: 4, 0x10: 25 });

  // User explicitly picks Day during the night: auto must not flip it back until the next boundary.
  await bg.ask('applyMode', { displayKey: key, modeId: 'coding', variant: 'day' });
  s = await bg.ask('getState');
  assert.ok(s.active.holdUntil > Date.now());
  bg.listeners.alarm[0]({ name: 'auto-day-night' });
  await new Promise((r) => setTimeout(r, 300));
  assert.equal((await bg.ask('getState')).active.variant, 'day');
  assert.equal((await bg.read(key, [0x10]))[0x10], 60);
});
