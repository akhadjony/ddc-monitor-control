import { buildControls, codesForGroups, DISPLAY_MODES, GROUPS, hex, labelFor, LINKED_PRESET_CODES, parseCapabilities } from './lib/mccs.js';
import { CODES, MODES, monitorContext, PRESET_SETTLE_MS, summarize } from './lib/modes.js';
import { periodAt } from './lib/schedule.js';
import { ICONS } from './icons.js';
import { helpFor, issueText } from './lib/platform.js';

/* ---------------- messaging ---------------- */

export function api(type, payload = {}) {
  return new Promise((resolve, reject) => {
    chrome.runtime.sendMessage({ type, ...payload }, (res) => {
      const err = chrome.runtime.lastError;
      if (err) return reject(Object.assign(new Error(err.message), { code: 'EXTENSION' }));
      if (!res) return reject(Object.assign(new Error('No response from the extension'), { code: 'EXTENSION' }));
      if (res.ok) resolve(res.result);
      else reject(Object.assign(new Error(res.error?.message ?? 'Error'), { code: res.error?.code }));
    });
  });
}

/* ---------------- state ---------------- */

const TABS = [
  { id: 'modes', title: 'Modes', groups: [] },
  { id: 'picture', title: 'Picture', groups: ['picture', 'color', 'audio'] },
  { id: 'system', title: 'System', groups: ['system', 'maintenance'] },
  { id: 'advanced', title: 'Advanced', groups: ['advanced'] },
  { id: 'info', title: 'Info', groups: ['info'] },
];

const store = {
  get(key, fallback) {
    try {
      return localStorage.getItem(key) ?? fallback;
    } catch {
      return fallback;
    }
  },
  set(key, value) {
    try {
      localStorage.setItem(key, value);
    } catch {
      /* storage unavailable */
    }
  },
};

const state = {
  data: null, // getState() result
  caps: null,
  values: {}, // { [code]: {current,max,type} | {error} }
  loading: new Set(),
  tab: TABS.some((t) => t.id === store.get('tab')) ? store.get('tab') : 'modes',
  busy: null, // { modeId, variant } while a mode is being applied
  result: null, // { level, text }
  dragging: false,
  addingCustom: false,
  os: undefined, // chrome.runtime.getPlatformInfo().os, read once
};

const $ = (id) => document.getElementById(id);
const displayKey = () => state.data?.display?.key;
const vendor = () => state.data?.display?.vendor;

/* ---------------- DOM helpers ---------------- */

function h(tag, attrs, ...children) {
  const el = document.createElement(tag);
  for (const [k, v] of Object.entries(attrs ?? {})) {
    if (v == null || v === false) continue;
    if (k === 'class') el.className = v;
    else if (k === 'svg') el.innerHTML = v; // static icon constants only
    else if (k.startsWith('on') && typeof v === 'function') el.addEventListener(k.slice(2).toLowerCase(), v);
    else if (k === 'value') el.value = v;
    else if (v === true) el.setAttribute(k, '');
    else el.setAttribute(k, String(v));
  }
  for (const c of children.flat(Infinity)) {
    if (c == null || c === false) continue;
    el.append(c instanceof Node ? c : document.createTextNode(String(c)));
  }
  return el;
}

const icon = (name, cls = 'icon') => h('span', { class: cls, svg: ICONS[name] ?? '', 'aria-hidden': 'true' });

let toastTimer;
function toast(text, ms = 3500) {
  const el = $('toast');
  el.textContent = text;
  el.hidden = false;
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => (el.hidden = true), ms);
}

const CONFIRM_COPY = {
  input: (c, label) => ({
    title: `Switch input to ${label}?`,
    body: "This computer's picture disappears until you switch back with the monitor's buttons or from the other device.",
    ok: 'Switch input',
  }),
  power: (c, label) => ({
    title: `Set power to “${label}”?`,
    body: "The screen goes dark. You may need the monitor's power button to turn it back on.",
    ok: 'Continue',
  }),
  osd: (c, label) => ({
    title: `Set on-screen menu to “${label}”?`,
    body: "If locked, the monitor's own buttons stop working until you unlock them here.",
    ok: 'Continue',
  }),
  reset: (c) => ({ title: `${c.name}?`, body: `${c.hint ?? ''} This cannot be undone from the extension.`, ok: 'Reset' }),
  raw: (c, label) => ({
    title: `Write ${label} to ${c.hex}?`,
    body: `This code is not documented, so its effect is unknown. Its current value is ${c.current != null ? hex(c.current, 4) : 'unknown'}; write that back to revert.`,
    ok: 'Write value',
  }),
};

function confirmAction(guard, control, label) {
  const copy = CONFIRM_COPY[guard]?.(control, label);
  if (!copy) return Promise.resolve(true);
  const dlg = $('confirm');
  $('confirm-icon').innerHTML = ICONS.warn;
  $('confirm-title').textContent = copy.title;
  $('confirm-body').textContent = copy.body;
  $('confirm-ok').textContent = copy.ok;
  return new Promise((resolve) => {
    dlg.addEventListener('close', () => resolve(dlg.returnValue === 'ok'), { once: true });
    dlg.returnValue = 'cancel';
    dlg.showModal();
    $('confirm-cancel').focus();
  });
}

/* ---------------- loading ---------------- */

async function readOs() {
  try {
    const info = await chrome.runtime.getPlatformInfo();
    if (info?.os) return info.os;
  } catch {
    /* stand-in pages (store images) have no getPlatformInfo */
  }
  return 'mac'; // the only OS earlier versions supported
}

async function loadState({ refresh = false } = {}) {
  setRefreshing(true);
  if (!state.data || refresh) renderStatus('loading');
  if (state.os === undefined) state.os = await readOs();
  try {
    state.data = await api('getState', { refresh });
  } catch (e) {
    state.data = { status: 'error', error: { code: e.code, message: e.message } };
  }
  setRefreshing(false);
  state.values = {};
  state.loading.clear();
  state.caps = state.data.status === 'ok' ? parseCapabilities(state.data.capsRaw) : null;
  render();
  if (state.data.status === 'ok') {
    await ensureValues(currentTab().groups);
    // Prefetch the Picture tab so switching to it is instant.
    ensureValues(TABS[1].groups);
  }
}

function currentTab() {
  return TABS.find((t) => t.id === state.tab) ?? TABS[0];
}

async function ensureValues(groups, { force = false } = {}) {
  if (!state.caps || !groups.length) return;
  const codes = codesForGroups(state.caps, groups, { vendor: vendor() }).filter(
    (c) => (force || !(c in state.values)) && !state.loading.has(c),
  );
  await readCodes(codes);
}

async function readCodes(codes) {
  if (!codes.length) return;
  codes.forEach((c) => state.loading.add(c));
  try {
    const { values } = await api('getValues', { displayKey: displayKey(), codes });
    for (const [k, v] of Object.entries(values)) state.values[Number(k)] = v;
  } catch (e) {
    toast(`Could not read the monitor: ${e.message}`);
  } finally {
    codes.forEach((c) => state.loading.delete(c));
    renderPanel();
  }
}

/* ---------------- writes ---------------- */

const throttles = new Map();

function queueSet(code, value) {
  const t = throttles.get(code) ?? { timer: null, pending: null };
  throttles.set(code, t);
  if (t.timer) {
    t.pending = value;
    return;
  }
  api('setValue', { displayKey: displayKey(), code, value }).catch(() => {});
  t.timer = setTimeout(function flush() {
    if (t.pending != null) {
      const v = t.pending;
      t.pending = null;
      api('setValue', { displayKey: displayKey(), code, value: v }).catch(() => {});
      t.timer = setTimeout(flush, 120);
    } else {
      t.timer = null;
    }
  }, 120);
}

async function commitSet(code, value, { name } = {}) {
  const t = throttles.get(code);
  if (t) {
    clearTimeout(t.timer);
    throttles.delete(code);
  }
  try {
    const r = await api('setValue', { displayKey: displayKey(), code, value, verify: true });
    const prev = state.values[code] ?? {};
    state.values[code] = { ...prev, ...(r.readback ?? {}), current: r.readback?.current ?? value };
    if (r.verified === false) toast(`The monitor kept ${name ?? hex(code)} at ${r.readback?.current ?? '?'}.`);
    return r;
  } catch (e) {
    toast(`Could not change ${name ?? hex(code)}: ${e.message}`);
    throw e;
  }
}

async function afterPresetChange() {
  await new Promise((r) => setTimeout(r, PRESET_SETTLE_MS));
  const linked = [...LINKED_PRESET_CODES, CODES.BRIGHTNESS, CODES.CONTRAST, CODES.SHARPNESS].filter((c) => state.caps.vcp.has(c));
  await readCodes(linked);
}

async function applyMode(modeId, variant) {
  if (state.busy) return;
  state.busy = { modeId, variant };
  state.result = null;
  renderPanel();
  try {
    const r = await api('applyMode', { displayKey: displayKey(), modeId, variant });
    const where = variant ? ` · ${variant === 'day' ? 'Day' : 'Night'}` : '';
    if (r.ok) state.result = { level: 'ok', text: `${r.modeName}${where} applied.` };
    else {
      const refused = r.failed.map((f) => f.label).join(', ');
      state.result = { level: 'warn', text: `${r.modeName}${where} applied, but the monitor did not accept: ${refused}.` };
    }
    state.data.active = { modeId, variant, custom: !variant };
    state.data.canUndo = true;
    // Values changed on the monitor: re-read whatever has been loaded.
    const loaded = Object.keys(state.values).map(Number);
    state.values = {};
    state.busy = null;
    renderPanel();
    await readCodes(loaded.length ? loaded : codesForGroups(state.caps, ['picture'], { vendor: vendor() }));
  } catch (e) {
    state.result = { level: 'err', text: `Could not apply the mode: ${e.message}` };
  } finally {
    state.busy = null;
    renderPanel();
  }
}

async function undo() {
  if (state.busy) return;
  state.busy = { undo: true };
  renderPanel();
  try {
    const r = await api('undo', { displayKey: displayKey() });
    state.result = r.ok
      ? { level: 'ok', text: 'Previous picture settings restored.' }
      : { level: 'warn', text: `Restored, except: ${r.failed.map((f) => f.label).join(', ')}.` };
    state.data.canUndo = false;
    state.data.active = null;
    const loaded = Object.keys(state.values).map(Number);
    state.values = {};
    state.busy = null;
    await readCodes(loaded);
  } catch (e) {
    state.result = { level: 'err', text: e.message };
  } finally {
    state.busy = null;
    renderPanel();
  }
}

async function saveSettings(patch) {
  try {
    state.data.settings = await api('saveSettings', { patch });
  } catch (e) {
    toast(e.message);
  }
  renderPanel();
}

/* ---------------- header ---------------- */

function setRefreshing(on) {
  $('refresh').classList.toggle('spin', on);
}

function renderHeader() {
  const d = state.data;
  const name = $('monitor-name');
  const sub = $('monitor-sub');
  sub.replaceChildren();
  if (!d || d.status === 'loading') {
    name.textContent = 'Monitor Control';
    sub.append('Looking for your monitor…');
    return;
  }
  if (d.display) {
    name.textContent = d.display.name || 'External display';
    const ok = d.status === 'ok';
    sub.append(
      h('span', { class: `dot ${ok ? 'ok' : 'bad'}` }),
      ok ? `DDC/CI connected${state.caps?.model ? ` · ${state.caps.model}` : ''}` : 'DDC/CI not available',
    );
    if (d.mock) sub.append(h('span', { class: 'badge' }, 'Simulated'));
  } else {
    name.textContent = 'Monitor Control';
    sub.append(d.status === 'no-host' ? 'Helper app missing' : d.status === 'no-display' ? 'No external monitor' : 'Not connected');
  }
}

/* ---------------- top-level views ---------------- */

function renderStatus(kind) {
  if (kind === 'loading') {
    $('view').replaceChildren(
      h('div', { class: 'state' }, h('div', { class: 'spinner', role: 'progressbar', 'aria-label': 'Loading' }), h('p', {}, 'Looking for your monitor…')),
    );
  }
}

function retryButton(label = 'Try again') {
  return h('button', { class: 'btn primary', onclick: () => loadState({ refresh: true }) }, icon('refresh'), label);
}

/** Text and {code} parts (lib/platform.js) as DOM children. */
function richText(parts) {
  return (Array.isArray(parts) ? parts : [parts]).map((p) => (typeof p === 'string' ? p : h('code', {}, p.code)));
}

/** Help for this OS. An OS without its own help only gets past the no-host view if a helper
 * answered, so it falls back to the Linux tips, which name no OS. */
const osHelp = () => helpFor(state.os) ?? helpFor('linux');

function viewNoHost() {
  const help = helpFor(state.os);
  if (!help) {
    return h(
      'div',
      { class: 'state' },
      icon('plug', 'big bad'),
      h('h2', {}, 'This computer isn’t supported'),
      h('p', {}, 'DDC Monitor Control works on macOS (Apple Silicon), Linux and Windows. ChromeOS can’t run the helper app it needs.'),
    );
  }
  return h(
    'div',
    { class: 'state' },
    icon('plug', 'big bad'),
    h('h2', {}, state.data.error?.code === 'HOST_FORBIDDEN' ? 'Helper app needs updating' : 'Helper app not installed'),
    h('p', {}, `Chrome can’t talk to a monitor by itself. A small, free helper app ${help.where} does the DDC/CI work.`),
    state.data.error?.code === 'HOST_FORBIDDEN'
      ? h('p', {}, 'The helper is installed but was set up for a different copy of this extension. Get the latest version from GitHub and run its installer again.')
      : h(
          'ol',
          {},
          help.installSteps.map((step) => h('li', {}, richText(step))),
          h('li', {}, 'Come back here and click ', h('b', {}, 'Try again'), '.'),
        ),
    h('a', { class: 'btn', href: help.installUrl, target: '_blank', rel: 'noopener' }, icon('external'), 'Open the install guide'),
    retryButton(),
    h('p', { class: 'fine' }, help.note),
  );
}

function viewNoDisplay() {
  return h(
    'div',
    { class: 'state' },
    icon('monitor', 'big'),
    h('h2', {}, 'No external monitor found'),
    h('p', {}, osHelp().noDisplay),
    retryButton(),
  );
}

function viewNoDdc() {
  const name = state.data.display?.name || 'This monitor';
  const issue = issueText(state.data.display?.issue);
  return h(
    'div',
    { class: 'state' },
    icon('warn', 'big bad'),
    h('h2', {}, "Your monitor won't support setting changes like that"),
    h('p', {}, `${name} is connected, but it does not answer DDC/CI commands, so its settings cannot be changed from this computer.`),
    h(
      'ul',
      {},
      issue && h('li', {}, richText(issue)),
      osHelp().noDdcTips.map((tip) => h('li', {}, tip)),
    ),
    retryButton('Check again'),
  );
}

function viewError() {
  return h(
    'div',
    { class: 'state' },
    icon('warn', 'big bad'),
    h('h2', {}, 'Something went wrong'),
    h('p', {}, state.data.error?.message ?? 'Unknown error'),
    retryButton(),
  );
}

function render() {
  renderHeader();
  const d = state.data;
  const view = $('view');
  if (!d) return renderStatus('loading');
  if (d.status === 'no-host') return view.replaceChildren(viewNoHost());
  if (d.status === 'no-display') return view.replaceChildren(viewNoDisplay());
  if (d.status === 'no-ddc') return view.replaceChildren(viewNoDdc());
  if (d.status !== 'ok') return view.replaceChildren(viewError());

  const tabs = h(
    'nav',
    { class: 'tabs', role: 'tablist' },
    TABS.map((t) =>
      h(
        'button',
        {
          class: 'tab',
          role: 'tab',
          id: `tab-${t.id}`,
          'aria-selected': String(t.id === state.tab),
          'aria-controls': 'panel',
          onclick: () => selectTab(t.id),
        },
        t.title,
      ),
    ),
  );
  view.replaceChildren(tabs, h('section', { class: 'panel', id: 'panel', role: 'tabpanel' }));
  renderPanel();
}

function selectTab(id) {
  state.tab = id;
  store.set('tab', id);
  document.querySelectorAll('.tab').forEach((b) => b.setAttribute('aria-selected', String(b.id === `tab-${id}`)));
  renderPanel();
  ensureValues(currentTab().groups);
}

function renderPanel() {
  const panel = $('panel');
  if (!panel || state.data?.status !== 'ok') return;
  if (state.dragging) return; // never rebuild a slider under the user's pointer
  const scroll = $('view').scrollTop;
  const builders = { modes: panelModes, picture: panelPicture, system: panelSystem, advanced: panelAdvanced, info: panelInfo };
  panel.replaceChildren(...[builders[state.tab]()].flat());
  $('view').scrollTop = scroll;
}

/* ---------------- Modes tab ---------------- */

function resultLine() {
  if (!state.result) return null;
  const { level, text } = state.result;
  return h('div', { class: `result ${level}` }, icon(level === 'ok' ? 'check' : 'warn'), h('span', {}, text));
}

function panelModes() {
  const d = state.data;
  const ctx = monitorContext(state.caps, state.values);
  const auto = d.settings.auto;
  const period = periodAt(new Date(), auto);
  const active = d.active;

  const autoCard = h(
    'div',
    { class: 'card' },
    h(
      'div',
      { class: 'auto-row' },
      icon(period === 'day' ? 'sun' : 'moon', 'mode-icon'),
      h(
        'div',
        { class: 'txt' },
        h('b', {}, 'Auto day / night'),
        h(
          'span',
          {},
          auto.enabled
            ? active && !active.custom
              ? `Following the schedule · now ${period === 'day' ? 'Day' : 'Night'}`
              : 'Pick a mode below and it will follow the schedule'
            : `Switch between Day and Night automatically`,
        ),
      ),
      h(
        'label',
        { class: 'switch', title: 'Auto day / night' },
        h('input', {
          type: 'checkbox',
          role: 'switch',
          'aria-label': 'Auto day / night',
          checked: auto.enabled,
          onchange: (e) => saveSettings({ auto: { enabled: e.target.checked } }),
        }),
        h('span'),
      ),
    ),
    auto.enabled &&
      h(
        'div',
        { class: 'times' },
        h('label', {}, 'Day starts', h('input', { type: 'time', value: auto.dayStart, onchange: (e) => saveSettings({ auto: { dayStart: e.target.value } }) })),
        h('label', {}, 'Night starts', h('input', { type: 'time', value: auto.nightStart, onchange: (e) => saveSettings({ auto: { nightStart: e.target.value } }) })),
      ),
  );

  const cards = MODES.map((mode) => {
    const isActive = active && active.modeId === mode.id;
    return h(
      'div',
      { class: `mode${isActive ? ' active' : ''}`, 'data-mode': mode.id },
      h(
        'div',
        { class: 'mode-head' },
        icon(mode.icon, 'mode-icon'),
        h('div', { class: 'grow' }, h('div', { class: 'mode-name' }, mode.name), h('div', { class: 'mode-blurb' }, mode.blurb)),
      ),
      h(
        'div',
        { class: 'variants' },
        ['day', 'night'].map((v) => {
          const on = isActive && active.variant === v;
          const working = state.busy?.modeId === mode.id && state.busy?.variant === v;
          const sum = summarize(mode.variants[v], ctx);
          return h(
            'button',
            {
              class: `variant${on ? ' on' : ''}${working ? ' working' : ''}`,
              disabled: Boolean(state.busy),
              'aria-pressed': String(Boolean(on)),
              title: `${mode.name} · ${v === 'day' ? 'Day' : 'Night'}: ${sum}`,
              onclick: () => applyMode(mode.id, v),
            },
            icon(v === 'day' ? 'sun' : 'moon'),
            h('span', { class: 'v-text' }, h('span', { class: 'v-name' }, working ? 'Applying…' : v === 'day' ? 'Day' : 'Night'), h('span', { class: 'v-sum' }, sum)),
          );
        }),
      ),
    );
  });

  return [autoCard, resultLine(), h('div', { class: 'modes' }, cards), customCard(), undoRow()].filter(Boolean);
}

function customSummary(values) {
  const parts = [];
  const dm = values[CODES.DISPLAY_MODE];
  const cp = values[CODES.COLOR_PRESET];
  if (dm != null && dm !== 0) parts.push(DISPLAY_MODES[dm] ?? hex(dm));
  else if (cp != null) parts.push(labelFor(CODES.COLOR_PRESET, cp));
  if (values[CODES.BRIGHTNESS] != null) parts.push(`${values[CODES.BRIGHTNESS]} brightness`);
  return parts.join(' · ');
}

function customCard() {
  const list = (state.data.customModes ?? []).filter((m) => !m.displayKey || m.displayKey === displayKey());
  const active = state.data.active;
  const form = state.addingCustom
    ? h(
        'form',
        {
          class: 'inline-form',
          onsubmit: async (e) => {
            e.preventDefault();
            const name = e.target.elements.name.value;
            try {
              const mode = await api('saveCustomMode', { displayKey: displayKey(), name });
              state.data.customModes = [...(state.data.customModes ?? []), mode];
              state.addingCustom = false;
              toast(`Saved “${mode.name}”.`);
            } catch (err) {
              toast(err.message);
            }
            renderPanel();
          },
        },
        h('input', { type: 'text', name: 'name', placeholder: 'Name, e.g. Evening design', maxlength: '40', required: true, 'aria-label': 'Mode name' }),
        h('button', { class: 'btn primary small', type: 'submit' }, 'Save'),
        h('button', { class: 'btn ghost small', type: 'button', onclick: () => ((state.addingCustom = false), renderPanel()) }, 'Cancel'),
      )
    : h(
        'button',
        { class: 'btn small', onclick: () => ((state.addingCustom = true), renderPanel(), $('panel').querySelector('input[name=name]')?.focus()) },
        icon('plus'),
        'Save current picture as a mode',
      );
  return h(
    'div',
    { class: 'card' },
    h('h3', {}, 'My modes'),
    list.length
      ? h(
          'div',
          { class: 'custom-list' },
          list.map((m) =>
            h(
              'div',
              { class: 'custom-item' },
              icon('star', 'mode-icon'),
              h('div', { class: 'grow' }, h('div', { class: 'nm' }, m.name), h('div', { class: 'sm' }, customSummary(m.values))),
              h(
                'button',
                { class: `btn small${active?.modeId === m.id ? ' primary' : ''}`, disabled: Boolean(state.busy), onclick: () => applyMode(m.id, null) },
                state.busy?.modeId === m.id ? 'Applying…' : 'Apply',
              ),
              h(
                'button',
                {
                  class: 'btn ghost icon-only',
                  title: `Delete ${m.name}`,
                  'aria-label': `Delete ${m.name}`,
                  onclick: async () => {
                    await api('deleteCustomMode', { id: m.id });
                    state.data.customModes = state.data.customModes.filter((x) => x.id !== m.id);
                    renderPanel();
                  },
                },
                icon('close'),
              ),
            ),
          ),
        )
      : h('p', { class: 'note' }, 'Tune the Picture tab the way you like, then save it here.'),
    form,
  );
}

function undoRow() {
  if (!state.data.canUndo) return null;
  return h(
    'button',
    { class: 'btn block', disabled: Boolean(state.busy), onclick: undo },
    icon('undo'),
    state.busy?.undo ? 'Restoring…' : 'Undo last mode change',
  );
}

/* ---------------- control rows ---------------- */

function controlsFor(groups) {
  return buildControls(state.caps, state.values, { vendor: vendor() }).filter((c) => groups.includes(c.group));
}

function rangeRow(c) {
  const loading = !c.loaded && !c.error;
  const valueLabel = h('span', { class: 'val' }, c.loaded ? String(c.current) : loading ? '…' : '—');
  const input = h('input', {
    type: 'range',
    min: '0',
    max: String(c.max ?? 100),
    step: '1',
    disabled: !c.loaded,
    'aria-label': c.name,
    'data-code': c.code,
  });
  input.value = String(c.current ?? 0);
  const endDrag = () => {
    if (!state.dragging) return;
    state.dragging = false;
  };
  input.addEventListener('pointerdown', () => (state.dragging = true));
  input.addEventListener('pointerup', endDrag);
  input.addEventListener('input', () => {
    valueLabel.textContent = input.value;
    queueSet(c.code, Number(input.value));
  });
  input.addEventListener('change', async () => {
    endDrag();
    try {
      const r = await commitSet(c.code, Number(input.value), { name: c.name });
      valueLabel.textContent = String(r.readback?.current ?? input.value);
    } catch {
      /* toast shown */
    }
  });
  return h(
    'div',
    { class: 'ctl' },
    h('div', { class: 'ctl-head' }, h('label', {}, c.name), valueLabel),
    input,
    c.error && h('div', { class: 'ctl-err' }, `Not readable right now (${c.error})`),
  );
}

function presetHint(c) {
  if (c.code !== CODES.COLOR_PRESET) return c.hint;
  const dm = state.values[CODES.DISPLAY_MODE];
  if (dm?.current && dm.current !== 0) return `Set by ${DISPLAY_MODES[dm.current] ?? 'the current'} mode. Picking a colour preset switches back to Standard.`;
  return null;
}

function enumRow(c) {
  const select = h(
    'select',
    { disabled: !c.loaded, 'aria-label': c.name, 'data-code': c.code },
    !c.loaded && h('option', {}, c.error ? 'Unavailable' : 'Loading…'),
    (c.options ?? []).map((o) => h('option', { value: String(o.value) }, o.label)),
  );
  if (c.loaded) select.value = String(c.current);
  select.addEventListener('change', async () => {
    const value = Number(select.value);
    const label = c.options.find((o) => o.value === value)?.label ?? hex(value);
    if (c.guard && !(await confirmAction(c.guard, c, label))) {
      select.value = String(c.current);
      return;
    }
    try {
      await commitSet(c.code, value, { name: c.name });
      toast(`${c.name}: ${label}`);
      if (LINKED_PRESET_CODES.includes(c.code)) await afterPresetChange();
      else renderPanel();
    } catch {
      select.value = String(c.current);
    }
  });
  const hint = presetHint(c) ?? c.hint;
  return h(
    'div',
    { class: 'ctl' },
    h('div', { class: 'ctl-inline' }, h('label', {}, c.name), select),
    hint && h('div', { class: 'ctl-hint' }, hint),
  );
}

function actionRow(c) {
  return h(
    'div',
    { class: 'ctl ctl-inline' },
    h('div', {}, h('label', {}, c.name), c.hint && h('div', { class: 'ctl-hint' }, c.hint)),
    h(
      'button',
      {
        class: 'btn small',
        onclick: async () => {
          if (!(await confirmAction(c.guard ?? 'reset', c))) return;
          try {
            await api('setValue', { displayKey: displayKey(), code: c.code, value: c.actionValue ?? 1, verify: false });
            toast(`${c.name}: done`);
            const loaded = Object.keys(state.values).map(Number);
            state.values = {};
            await new Promise((r) => setTimeout(r, 800));
            await readCodes(loaded);
          } catch (e) {
            toast(e.message);
          }
        },
      },
      'Reset',
    ),
  );
}

function rawRow(c) {
  const expert = state.data.settings.expert;
  const current = c.loaded ? `${hex(c.current, 4)} (${c.current})` : c.error ? `unreadable (${c.error})` : '…';
  const row = h(
    'div',
    { class: 'ctl' },
    h('div', { class: 'ctl-head' }, h('label', {}, c.name), h('span', { class: 'val' }, current)),
    h('div', { class: 'ctl-hint' }, c.hint, c.loaded ? ` · max ${hex(c.max, 4)}` : '', c.options ? ` · listed values: ${c.options.map((o) => o.label).join(' ')}` : ''),
  );
  if (expert) {
    const input = h('input', { type: 'text', placeholder: 'value, e.g. 0x01', 'aria-label': `New value for ${c.hex}`, value: c.loaded ? hex(c.current) : '' });
    const form = h(
      'form',
      {
        class: 'inline-form',
        onsubmit: async (e) => {
          e.preventDefault();
          const text = input.value.trim();
          const value = /^0x/i.test(text) ? parseInt(text, 16) : Number(text);
          if (!Number.isInteger(value) || value < 0 || value > 0xffff) return toast('Enter a number from 0 to 65535 (or 0x0000–0xFFFF).');
          if (!(await confirmAction('raw', c, hex(value, value > 0xff ? 4 : 2)))) return;
          try {
            const r = await commitSet(c.code, value, { name: c.hex });
            toast(`${c.hex} now reads ${hex(r.readback?.current ?? value, 4)}`);
          } catch {
            /* toast shown */
          }
          renderPanel();
        },
      },
      input,
      h('button', { class: 'btn small', type: 'submit' }, 'Write'),
    );
    row.append(form);
  }
  return row;
}

function controlRow(c) {
  if (c.kind === 'range') return rangeRow(c);
  if (c.kind === 'enum') return enumRow(c);
  if (c.kind === 'action') return actionRow(c);
  if (c.kind === 'raw') return rawRow(c);
  return h('div', { class: 'ctl ctl-inline' }, h('label', {}, c.name), h('span', { class: 'val' }, c.text ?? (c.error ? '—' : '…')));
}

function groupCards(groups, notes = {}) {
  const controls = controlsFor(groups);
  return GROUPS.filter((g) => groups.includes(g.id))
    .map((g) => {
      const rows = controls.filter((c) => c.group === g.id);
      if (!rows.length) return null;
      return h('div', { class: 'card', 'data-group': g.id }, h('h3', {}, g.title), notes[g.id] && h('p', { class: 'note' }, notes[g.id]), rows.map(controlRow));
    })
    .filter(Boolean);
}

/* ---------------- other tabs ---------------- */

function panelPicture() {
  const cards = groupCards(['picture', 'color', 'audio'], {
    color: 'On most monitors these only take effect with a User colour preset.',
  });
  return cards.length ? cards : h('p', { class: 'note' }, 'This monitor reports no picture controls.');
}

function panelSystem() {
  const cards = groupCards(['system', 'maintenance']);
  return cards.length ? cards : h('p', { class: 'note' }, 'This monitor reports no system controls.');
}

function panelAdvanced() {
  const expert = state.data.settings.expert;
  return [
    h(
      'div',
      { class: 'card' },
      h(
        'div',
        { class: 'auto-row' },
        h('div', { class: 'txt' }, h('b', {}, 'Expert mode'), h('span', {}, 'Allow writing undocumented manufacturer codes')),
        h(
          'label',
          { class: 'switch' },
          h('input', { type: 'checkbox', role: 'switch', 'aria-label': 'Expert mode', checked: expert, onchange: (e) => saveSettings({ expert: e.target.checked }) }),
          h('span'),
        ),
      ),
      h(
        'div',
        { class: 'warn-box', style: 'margin-top:10px' },
        icon('warn'),
        h('span', {}, 'These codes are not documented. Writing them can change inputs, split-screen or other settings. Each write asks first.'),
      ),
    ),
    ...groupCards(['advanced']),
  ];
}

function panelInfo() {
  const d = state.data;
  const caps = state.caps;
  const rows = [
    ['Name', d.display.name],
    ['Model', caps.model ?? '—'],
    ['Manufacturer', d.display.vendor],
    ['Serial', d.display.serialText || String(d.display.serial || '—')],
    ['Year', d.display.year || '—'],
    ['MCCS from capabilities', caps.mccsVersion ?? '—'],
    ['Supported codes', String(caps.vcp.size)],
    ['Helper version', d.hostVersion + (d.mock ? ' (simulated monitor)' : '')],
  ];
  const info = controlsFor(['info']);
  return [
    h('div', { class: 'card' }, h('h3', {}, 'Monitor'), h('dl', { class: 'kv' }, rows.map(([k, v]) => [h('dt', {}, k), h('dd', {}, String(v))]))),
    info.length && h('div', { class: 'card' }, h('h3', {}, 'Live readings'), h('dl', { class: 'kv' }, info.map((c) => [h('dt', {}, c.name), h('dd', {}, c.text ?? (c.error ? '—' : '…'))]))),
    h(
      'div',
      { class: 'card' },
      h('details', {}, h('summary', {}, d.capsFallback ? 'Capabilities (monitor did not report them; using common codes)' : 'Raw capabilities string'), h('pre', { class: 'caps' }, d.capsRaw)),
    ),
    d.displays.length > 1 &&
      h(
        'div',
        { class: 'card' },
        h('h3', {}, 'Displays'),
        h(
          'select',
          {
            'aria-label': 'Display',
            onchange: async (e) => {
              await api('selectDisplay', { displayKey: e.target.value });
              loadState({ refresh: false });
            },
          },
          d.displays.map((x) => h('option', { value: x.key, selected: x.key === d.display.key }, `${x.name}${x.ddc ? '' : ' (no DDC)'}`)),
        ),
      ),
  ].filter(Boolean);
}

/* ---------------- boot ---------------- */

function boot() {
  const params = new URLSearchParams(location.search);
  if (params.get('view') === 'tab') document.body.classList.add('in-tab');
  $('brand-icon').innerHTML = ICONS.monitor;
  $('refresh').innerHTML = ICONS.refresh;
  $('open-tab').innerHTML = ICONS.external;
  $('refresh').addEventListener('click', () => loadState({ refresh: true }));
  $('open-tab').hidden = document.body.classList.contains('in-tab');
  $('open-tab').addEventListener('click', () => {
    chrome.tabs.create({ url: chrome.runtime.getURL('popup.html?view=tab') });
    window.close();
  });
  window.addEventListener('pointerup', () => {
    if (state.dragging) state.dragging = false;
  });
  loadState();
}

boot();
