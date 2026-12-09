// MCCS (Monitor Control Command Set) knowledge: parses a monitor's DDC/CI
// capabilities string and turns it into a list of controls the UI can render.
// Pure module: no chrome.* APIs, so it runs under Node tests too.

export const hex = (n, width = 2) => '0x' + Number(n).toString(16).toUpperCase().padStart(width, '0');

export const COLOR_PRESETS = {
  0x01: 'sRGB',
  0x02: 'Native',
  0x03: '4000K',
  0x04: '5000K',
  0x05: '6500K',
  0x06: '7500K',
  0x07: '8200K',
  0x08: '9300K',
  0x09: '10000K',
  0x0a: '11500K',
  0x0b: 'User 1',
  0x0c: 'User 2',
  0x0d: 'User 3',
};

export const DISPLAY_MODES = {
  0x00: 'Standard',
  0x01: 'Productivity',
  0x02: 'Mixed',
  0x03: 'Movie',
  0x04: 'User',
  0x05: 'Game',
  0x06: 'Sports',
  0x07: 'Professional',
  0x08: 'Standard (low power)',
  0x09: 'Low power',
  0x0a: 'Demo',
  0xf0: 'Dynamic contrast',
};

export const INPUT_SOURCES = {
  0x01: 'VGA 1',
  0x02: 'VGA 2',
  0x03: 'DVI 1',
  0x04: 'DVI 2',
  0x05: 'Composite 1',
  0x06: 'Composite 2',
  0x07: 'S-Video 1',
  0x08: 'S-Video 2',
  0x09: 'Tuner 1',
  0x0a: 'Tuner 2',
  0x0b: 'Tuner 3',
  0x0c: 'Component 1',
  0x0d: 'Component 2',
  0x0e: 'Component 3',
  0x0f: 'DisplayPort 1',
  0x10: 'DisplayPort 2',
  0x11: 'HDMI 1',
  0x12: 'HDMI 2',
  0x19: 'USB-C / Thunderbolt',
  0x1b: 'USB-C',
};

export const OSD_LANGUAGES = {
  0x01: 'Chinese (Traditional)',
  0x02: 'English',
  0x03: 'French',
  0x04: 'German',
  0x05: 'Italian',
  0x06: 'Japanese',
  0x07: 'Korean',
  0x08: 'Portuguese (Portugal)',
  0x09: 'Russian',
  0x0a: 'Spanish',
  0x0b: 'Swedish',
  0x0c: 'Turkish',
  0x0d: 'Chinese (Simplified)',
  0x0e: 'Portuguese (Brazil)',
};

const TECHNOLOGY = {
  1: 'CRT (shadow mask)', 2: 'CRT (aperture grille)', 3: 'LCD (active matrix)', 4: 'LCoS',
  5: 'Plasma', 6: 'OLED', 7: 'Electroluminescent', 8: 'Dynamic MEM', 9: 'Static MEM',
};
const SUBPIXEL = {
  0: 'Undefined', 1: 'RGB vertical stripe', 2: 'RGB horizontal stripe', 3: 'BGR vertical stripe',
  4: 'BGR horizontal stripe', 5: 'Quad pixel (RGGB)', 6: 'Quad pixel (GBRG)', 7: 'Delta', 8: 'Mosaic',
};

const enumText = (table) => (v) => table[v.current] ?? hex(v.current);

// kind: range (slider) | enum (select) | action (button) | info (read-only) | raw (expert only)
// guard: requires an explicit confirmation before writing.
export const VCP_TABLE = {
  0x02: { name: 'New control value', kind: 'info', hidden: true },
  0x04: { name: 'Restore factory defaults', kind: 'action', group: 'maintenance', guard: 'reset', actionValue: 1,
    hint: 'Resets every monitor setting to factory defaults.' },
  0x05: { name: 'Restore brightness & contrast', kind: 'action', group: 'maintenance', guard: 'reset', actionValue: 1,
    hint: 'Resets brightness and contrast to factory defaults.' },
  0x06: { name: 'Restore geometry defaults', kind: 'action', group: 'maintenance', guard: 'reset', actionValue: 1 },
  0x08: { name: 'Restore color defaults', kind: 'action', group: 'maintenance', guard: 'reset', actionValue: 1,
    hint: 'Resets color temperature and RGB gains to factory defaults.' },
  0x10: { name: 'Brightness', kind: 'range', group: 'picture', order: 3 },
  0x12: { name: 'Contrast', kind: 'range', group: 'picture', order: 4 },
  0x14: { name: 'Color preset', kind: 'enum', group: 'picture', order: 2, values: COLOR_PRESETS },
  0x16: { name: 'Red gain', kind: 'range', group: 'color', order: 1 },
  0x18: { name: 'Green gain', kind: 'range', group: 'color', order: 2 },
  0x1a: { name: 'Blue gain', kind: 'range', group: 'color', order: 3 },
  0x52: { name: 'Active control', kind: 'info', hidden: true },
  0x60: { name: 'Input source', kind: 'enum', group: 'system', order: 1, values: INPUT_SOURCES, guard: 'input',
    valueMask: 0xff, hint: 'Switching away from this computer turns its picture off until you switch back.' },
  0x62: { name: 'Speaker volume', kind: 'range', group: 'audio', order: 1 },
  0x66: { name: 'Ambient light sensor', kind: 'info', group: 'info', format: (v) => String(v.current) },
  0x6c: { name: 'Red black level', kind: 'range', group: 'color', order: 4 },
  0x6e: { name: 'Green black level', kind: 'range', group: 'color', order: 5 },
  0x70: { name: 'Blue black level', kind: 'range', group: 'color', order: 6 },
  0x87: { name: 'Sharpness', kind: 'range', group: 'picture', order: 5 },
  0x8d: { name: 'Audio mute', kind: 'enum', group: 'audio', order: 2, values: { 0x01: 'Muted', 0x02: 'Unmuted' } },
  0xac: { name: 'Horizontal frequency', kind: 'info', group: 'info',
    format: (v) => `${((((v.max & 0xff) << 16) | v.current) / 1000).toFixed(1)} kHz` },
  0xae: { name: 'Refresh rate', kind: 'info', group: 'info', format: (v) => `${(v.current / 100).toFixed(2)} Hz` },
  0xb2: { name: 'Sub-pixel layout', kind: 'info', group: 'info', format: enumText(SUBPIXEL) },
  0xb6: { name: 'Panel technology', kind: 'info', group: 'info', format: enumText(TECHNOLOGY) },
  0xc6: { name: 'Application enable key', kind: 'info', hidden: true },
  0xc8: { name: 'Display controller', kind: 'info', group: 'info', format: (v) => hex(v.current, 4) },
  0xc9: { name: 'Firmware level', kind: 'info', group: 'info',
    format: (v) => `${(v.current >> 8).toString(16).toUpperCase()}.${(v.current & 0xff).toString(16).toUpperCase().padStart(2, '0')}` },
  0xca: { name: 'On-screen menu & buttons', kind: 'enum', group: 'system', order: 4, guard: 'osd',
    values: { 0x01: 'Locked (OSD disabled)', 0x02: 'Enabled' },
    hint: 'Locking can make the monitor buttons stop working until it is unlocked from here.' },
  0xcc: { name: 'Menu language', kind: 'enum', group: 'system', order: 2, values: OSD_LANGUAGES },
  0xd6: { name: 'Power', kind: 'enum', group: 'system', order: 3, guard: 'power',
    values: { 0x01: 'On', 0x02: 'Standby', 0x03: 'Suspend', 0x04: 'Off', 0x05: 'Off (power button)' },
    hint: 'Turning the monitor off may need its power button to turn it back on.' },
  0xdc: { name: 'Display mode', kind: 'enum', group: 'picture', order: 1, values: DISPLAY_MODES },
  0xdf: { name: 'MCCS version', kind: 'info', group: 'info', format: (v) => `${v.current >> 8}.${v.current & 0xff}` },
};

// Dell does not publish its 0xE0-0xFF codes; these hints come from community reports on
// similar Dell models and are shown as unverified.
const DELL_HINTS = {
  0xe7: 'Reported as USB / KVM switching on similar Dell models',
  0xe8: 'Reported as the PBP second input on similar Dell models',
  0xe9: 'Reported as the PIP/PBP layout on similar Dell models (00 = off)',
  0xf0: 'Reported as game features (e.g. FPS counter) on similar Dell models',
};

export const GROUPS = [
  { id: 'picture', title: 'Picture' },
  { id: 'color', title: 'Color gains' },
  { id: 'audio', title: 'Audio' },
  { id: 'system', title: 'Input & system' },
  { id: 'maintenance', title: 'Reset' },
  { id: 'info', title: 'Information' },
  { id: 'advanced', title: 'Manufacturer & unknown codes' },
];

// Codes whose values are linked on Dell monitors: they share one "Preset Mode".
export const LINKED_PRESET_CODES = [0xdc, 0x14];

// Used when a monitor answers DDC but not the capabilities request: probe the common controls.
export const FALLBACK_CAPS = '(prot(monitor)vcp(10 12 14 16 18 1A 60 62 87 D6 DC DF))';

function matchParen(s, open) {
  let depth = 0;
  for (let i = open; i < s.length; i++) {
    if (s[i] === '(') depth++;
    else if (s[i] === ')') {
      depth--;
      if (depth === 0) return i;
    }
  }
  return -1;
}

// Splits hex runs into bytes: "01 0F" -> [1, 15]; run-on "00F2" -> [0, 242].
export function parseHexList(body) {
  const out = [];
  for (const tok of String(body ?? '').match(/[0-9A-Fa-f]+/g) ?? []) {
    if (tok.length % 2 === 1) {
      out.push(parseInt(tok, 16) & 0xff);
      continue;
    }
    for (let k = 0; k < tok.length; k += 2) out.push(parseInt(tok.slice(k, k + 2), 16));
  }
  return out;
}

function parseVcpList(body) {
  const map = new Map();
  let i = 0;
  let last = null;
  while (i < body.length) {
    const ch = body[i];
    if (ch === '(') {
      const close = matchParen(body, i);
      const inner = body.slice(i + 1, close === -1 ? body.length : close);
      if (last !== null) map.set(last, parseHexList(inner));
      i = close === -1 ? body.length : close + 1;
      continue;
    }
    const m = /^[0-9A-Fa-f]+/.exec(body.slice(i));
    if (!m) {
      i++;
      continue;
    }
    const tok = m[0];
    for (let k = 0; k + 1 < tok.length; k += 2) {
      last = parseInt(tok.slice(k, k + 2), 16);
      if (!map.has(last)) map.set(last, null);
    }
    i += tok.length;
  }
  return map;
}

/**
 * Parses a DDC/CI capabilities string.
 * @returns {{raw:string, model:?string, type:?string, prot:?string, mccsVersion:?string,
 *            cmds:number[], vcp:Map<number, number[]|null>, fields:Object<string,string>}}
 */
export function parseCapabilities(raw) {
  const result = { raw: raw ?? '', model: null, type: null, prot: null, mccsVersion: null, cmds: [], vcp: new Map(), fields: {} };
  if (typeof raw !== 'string' || !raw.trim()) return result;
  let s = raw.replace(/\0+$/, '').trim();
  if (s.startsWith('(')) {
    const end = matchParen(s, 0);
    s = s.slice(1, end === -1 ? s.length : end);
  }
  let i = 0;
  while (i < s.length) {
    const m = /^\s*([A-Za-z_][A-Za-z0-9_]*)\s*\(/.exec(s.slice(i));
    if (!m) {
      i++;
      continue;
    }
    const open = i + m[0].length - 1;
    const close = matchParen(s, open);
    result.fields[m[1].toLowerCase()] = s.slice(open + 1, close === -1 ? s.length : close);
    i = close === -1 ? s.length : close + 1;
  }
  const f = result.fields;
  result.model = f.model?.trim() || null;
  result.type = f.type?.trim() || null;
  result.prot = f.prot?.trim() || null;
  result.mccsVersion = f.mccs_ver?.trim() || null;
  result.cmds = parseHexList(f.cmds);
  result.vcp = parseVcpList(f.vcp ?? '');
  return result;
}

/** Everything known about one VCP code, for a given monitor vendor. */
export function describeCode(code, { vendor } = {}) {
  const known = VCP_TABLE[code];
  if (known) return { code, hex: hex(code), group: known.group ?? 'info', ...known };
  const manufacturer = code >= 0xe0;
  return {
    code,
    hex: hex(code),
    name: manufacturer ? `${vendor === 'DEL' ? 'Dell' : 'Manufacturer'} code ${hex(code)}` : `Unknown code ${hex(code)}`,
    kind: 'raw',
    group: 'advanced',
    hint: vendor === 'DEL' ? DELL_HINTS[code] ?? 'Not documented by Dell' : 'Not documented by the manufacturer',
  };
}

export function labelFor(code, value) {
  const d = VCP_TABLE[code];
  return d?.values?.[value] ?? hex(value);
}

/** Codes worth reading for a group, limited to what the monitor reports. */
export function codesForGroups(caps, groups, opts = {}) {
  const want = new Set(groups);
  return [...caps.vcp.keys()].filter((code) => {
    const d = describeCode(code, opts);
    return !d.hidden && d.kind !== 'action' && want.has(d.group);
  });
}

/**
 * Builds the control model rendered by the popup.
 * @param caps    parsed capabilities
 * @param values  { [code]: {current, max, type} | {error} }
 */
export function buildControls(caps, values = {}, { vendor } = {}) {
  const controls = [];
  for (const [code, listed] of caps.vcp) {
    const d = describeCode(code, { vendor });
    if (d.hidden) continue;
    const v = values[code];
    const loaded = v != null && !('error' in v);
    const mask = d.valueMask ?? 0xffff;
    const control = {
      code,
      hex: d.hex,
      name: d.name,
      kind: d.kind,
      group: d.group,
      order: d.order ?? 100,
      guard: d.guard ?? null,
      hint: d.hint ?? null,
      loaded,
      error: v && 'error' in v ? v.error : null,
      current: loaded ? v.current & mask : null,
      max: loaded ? v.max : null,
      actionValue: d.actionValue ?? null,
      text: null,
      options: null,
    };
    if (d.kind === 'enum') {
      const allowed = listed && listed.length ? listed : Object.keys(d.values).map(Number);
      control.options = allowed.map((value) => ({ value, label: d.values[value] ?? hex(value) }));
      if (loaded && !allowed.includes(control.current)) {
        control.options.push({ value: control.current, label: d.values[control.current] ?? hex(control.current), unlisted: true });
      }
    }
    if (d.kind === 'raw' && listed && listed.length) {
      control.options = listed.map((value) => ({ value, label: hex(value) }));
    }
    if (d.kind === 'info' && loaded) control.text = d.format ? d.format(v) : String(v.current);
    controls.push(control);
  }
  const groupIndex = Object.fromEntries(GROUPS.map((g, i) => [g.id, i]));
  controls.sort((a, b) => (groupIndex[a.group] ?? 99) - (groupIndex[b.group] ?? 99) || a.order - b.order || a.code - b.code);
  return controls;
}
