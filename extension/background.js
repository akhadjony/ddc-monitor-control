// Service worker: owns the native-messaging connection to ddc-host and all monitor writes.
import { NativeClient, HostError } from './lib/native-client.js';
import { FALLBACK_CAPS, parseCapabilities } from './lib/mccs.js';
import { CODES, codesTouched, customModeCodes, findMode, monitorContext, planMode, planRestore, skipUnchanged } from './lib/modes.js';
import { DEFAULT_SCHEDULE, nextChange, periodAt } from './lib/schedule.js';
import { runWrites, takeSnapshot } from './lib/actions.js';

export const HOST_NAME = 'com.ddc_monitor_control.host';
const AUTO_ALARM = 'auto-day-night';

const client = new NativeClient({
  connect: () => chrome.runtime.connectNative(HOST_NAME),
  lastError: () => chrome.runtime.lastError?.message,
});
const call = (message, opts) => client.call(message, opts);

const DEFAULT_SETTINGS = { auto: { enabled: false, ...DEFAULT_SCHEDULE }, expert: false, selectedDisplay: null };

const errInfo = (e) => ({ code: e?.code ?? 'ERROR', message: e?.message ?? String(e) });

async function getSettings() {
  const { settings } = await chrome.storage.local.get('settings');
  return { ...DEFAULT_SETTINGS, ...settings, auto: { ...DEFAULT_SETTINGS.auto, ...settings?.auto } };
}

async function updateStore(key, fn) {
  const current = (await chrome.storage.local.get(key))[key];
  const next = fn(current);
  await chrome.storage.local.set({ [key]: next });
  return next;
}

async function capsRawFor(displayKey, refresh = false) {
  const { capsCache = {} } = await chrome.storage.local.get('capsCache');
  if (!refresh && capsCache[displayKey]) return capsCache[displayKey];
  try {
    const { raw } = await call({ cmd: 'capabilities', display: displayKey, refresh });
    await updateStore('capsCache', (c = {}) => ({ ...c, [displayKey]: raw }));
    return raw;
  } catch (e) {
    if (e.code === 'NO_HOST' || e.code === 'HOST_FORBIDDEN') throw e;
    return null; // monitor answers DDC but not the capabilities request
  }
}

async function getState({ refresh = false } = {}) {
  const settings = await getSettings();
  let detect;
  try {
    detect = await call({ cmd: 'detect' });
  } catch (e) {
    const status = e.code === 'NO_HOST' || e.code === 'HOST_FORBIDDEN' ? 'no-host' : 'error';
    return { status, error: errInfo(e), settings };
  }
  const { displays, hostVersion, mock } = detect;
  const base = { displays, hostVersion, mock, platform: detect.platform ?? null, settings };
  if (!displays.length) return { ...base, status: 'no-display' };
  const display =
    displays.find((d) => d.key === settings.selectedDisplay && d.ddc) ?? displays.find((d) => d.ddc) ?? displays[0];
  if (!display.ddc) return { ...base, display, status: 'no-ddc' };

  const capsRaw = await capsRawFor(display.key, refresh);
  const { active = {}, undo = {}, customModes = [] } = await chrome.storage.local.get(['active', 'undo', 'customModes']);
  return {
    ...base,
    status: 'ok',
    display,
    capsRaw: capsRaw ?? FALLBACK_CAPS,
    capsFallback: !capsRaw,
    active: active[display.key] ?? null,
    canUndo: Boolean(undo[display.key]),
    customModes,
  };
}

async function contextFor(displayKey) {
  const caps = parseCapabilities((await capsRawFor(displayKey)) ?? FALLBACK_CAPS);
  return { caps, ctx: monitorContext(caps) };
}

async function applyMode({ displayKey, modeId, variant, source = 'user' }) {
  const { caps } = await contextFor(displayKey);
  const { customModes = [] } = await chrome.storage.local.get('customModes');
  const mode = findMode(modeId, customModes);
  if (!mode) throw new HostError('BAD_ARGUMENT', 'Unknown mode');
  const spec = mode.custom ? null : mode.variants[variant];
  if (!mode.custom && !spec) throw new HostError('BAD_ARGUMENT', 'Unknown mode variant');

  const draft = mode.custom ? planRestore(mode.values, monitorContext(caps)) : planMode(spec, monitorContext(caps));
  // Always snapshot the linked preset codes: changing one silently changes the other.
  const snapshotCodes = [...new Set([...codesTouched(draft), CODES.DISPLAY_MODE, CODES.COLOR_PRESET])].filter((c) => caps.vcp.has(c));
  const { values } = await call({ cmd: 'getMany', display: displayKey, codes: snapshotCodes });
  const snapshot = {};
  for (const c of snapshotCodes) if (typeof values[c]?.current === 'number') snapshot[c] = values[c].current;

  const ctx = monitorContext(caps, values); // real maxima this time
  const plan = mode.custom ? planRestore(mode.values, ctx) : planMode(spec, ctx);
  const outcome = await runWrites(call, displayKey, skipUnchanged(plan.writes, snapshot));

  const settings = await getSettings();
  let holdUntil = null;
  if (source === 'user' && settings.auto.enabled && !mode.custom && variant !== periodAt(new Date(), settings.auto)) {
    holdUntil = nextChange(new Date(), settings.auto).getTime(); // respect a manual choice until the next switch
  }
  await updateStore('undo', (u = {}) => ({ ...u, [displayKey]: snapshot }));
  await updateStore('active', (a = {}) => ({
    ...a,
    [displayKey]: { modeId, variant: mode.custom ? null : variant, custom: Boolean(mode.custom), at: Date.now(), holdUntil, source },
  }));
  return { ...outcome, skipped: plan.skipped, modeName: mode.name, variant };
}

async function undo({ displayKey }) {
  const { undo: snapshots = {} } = await chrome.storage.local.get('undo');
  const snapshot = snapshots[displayKey];
  if (!snapshot) throw new HostError('NOTHING_TO_UNDO', 'There is nothing to undo.');
  const { ctx } = await contextFor(displayKey);
  const outcome = await runWrites(call, displayKey, planRestore(snapshot, ctx).writes);
  await updateStore('undo', (u = {}) => {
    const next = { ...u };
    delete next[displayKey];
    return next;
  });
  await updateStore('active', (a = {}) => ({ ...a, [displayKey]: null }));
  return outcome;
}

async function saveCustomMode({ displayKey, name }) {
  const clean = String(name ?? '').trim().slice(0, 40);
  if (!clean) throw new HostError('BAD_ARGUMENT', 'Give the mode a name.');
  const { caps } = await contextFor(displayKey);
  const ctx = monitorContext(caps);
  const preset = await takeSnapshot(call, displayKey, [CODES.COLOR_PRESET].filter((c) => ctx.supports(c)));
  const values = await takeSnapshot(call, displayKey, customModeCodes(ctx, preset[CODES.COLOR_PRESET]));
  const mode = { id: `custom-${Date.now()}`, name: clean, custom: true, values, displayKey };
  await updateStore('customModes', (list = []) => [...list, mode]);
  return mode;
}

async function deleteCustomMode({ id }) {
  await updateStore('customModes', (list = []) => list.filter((m) => m.id !== id));
  return true;
}

async function saveSettings({ patch }) {
  const before = await getSettings();
  const next = { ...before, ...patch, auto: { ...before.auto, ...patch?.auto } };
  await chrome.storage.local.set({ settings: next });
  if (next.auto.enabled && (!before.auto.enabled || patch?.auto)) {
    // New schedule: drop manual holds and switch now if needed.
    await updateStore('active', (a = {}) => Object.fromEntries(Object.entries(a).map(([k, v]) => [k, v && { ...v, holdUntil: null }])));
    await autoTick();
  }
  return next;
}

let autoRunning = false;
async function autoTick() {
  if (autoRunning) return;
  autoRunning = true;
  try {
    const settings = await getSettings();
    if (!settings.auto.enabled) return;
    const period = periodAt(new Date(), settings.auto);
    const { active = {} } = await chrome.storage.local.get('active');
    for (const [displayKey, a] of Object.entries(active)) {
      if (!a || a.custom || a.variant === period) continue;
      if (a.holdUntil && Date.now() < a.holdUntil) continue;
      try {
        await applyMode({ displayKey, modeId: a.modeId, variant: period, source: 'auto' });
      } catch (e) {
        console.warn('Auto day/night switch failed', displayKey, e);
      }
    }
  } finally {
    autoRunning = false;
  }
}

const handlers = {
  getState,
  getValues: ({ displayKey, codes }) => call({ cmd: 'getMany', display: displayKey, codes }),
  setValue: ({ displayKey, code, value, verify = false }) =>
    call({ cmd: 'set', display: displayKey, code, value, verify }, verify ? {} : { coalesceKey: `${displayKey}:${code}` }),
  applyMode,
  undo,
  saveCustomMode,
  deleteCustomMode,
  saveSettings,
  selectDisplay: ({ displayKey }) => saveSettings({ patch: { selectedDisplay: displayKey } }),
};

chrome.runtime.onMessage.addListener((msg, sender, sendResponse) => {
  if (sender.id !== chrome.runtime.id) return false;
  const handler = handlers[msg?.type];
  if (!handler) {
    sendResponse({ ok: false, error: { code: 'UNKNOWN', message: `Unknown request ${msg?.type}` } });
    return false;
  }
  Promise.resolve()
    .then(() => handler(msg))
    .then((result) => sendResponse({ ok: true, result }), (e) => sendResponse({ ok: false, error: errInfo(e) }));
  return true; // async response
});

function ensureAlarm() {
  chrome.alarms.get(AUTO_ALARM, (existing) => {
    if (!existing) chrome.alarms.create(AUTO_ALARM, { periodInMinutes: 1 });
  });
}

chrome.alarms.onAlarm.addListener((alarm) => {
  if (alarm.name === AUTO_ALARM) autoTick();
});
chrome.runtime.onInstalled.addListener(ensureAlarm);
chrome.runtime.onStartup.addListener(() => {
  ensureAlarm();
  autoTick();
});
