// Picture modes and the planner that turns a mode into DDC writes for a specific monitor.
// Pure module (no chrome.* APIs).

import { COLOR_PRESETS, DISPLAY_MODES, labelFor } from './mccs.js';

export const CODES = { DISPLAY_MODE: 0xdc, COLOR_PRESET: 0x14, BRIGHTNESS: 0x10, CONTRAST: 0x12, SHARPNESS: 0x87 };

const DISPLAY_MODE_VALUES = { standard: 0x00, productivity: 0x01, movie: 0x03, game: 0x05, sports: 0x06 };
const KELVIN = { 0x03: 4000, 0x04: 5000, 0x05: 6500, 0x06: 7500, 0x07: 8200, 0x08: 9300, 0x09: 10000, 0x0a: 11500 };
const DEFAULT_PRESETS = [0x01, 0x04, 0x05, 0x06, 0x08, 0x09];

// Settle time after switching the monitor's preset; the panel needs a moment before taking more writes.
export const PRESET_SETTLE_MS = 500;
const VALUE_SETTLE_MS = 40;

// Contrast 75 and sharpness 50 are Dell's neutral factory values: no clipping and no artificial edge halos.
const NEUTRAL = { contrast: 75, sharpness: 50 };

export const MODES = [
  {
    id: 'coding',
    name: 'Coding',
    icon: 'code',
    blurb: 'Accurate white for long sessions of text',
    variants: {
      day: { colorPreset: '6500K', brightness: 60, ...NEUTRAL },
      night: { colorPreset: '5000K', brightness: 25, ...NEUTRAL },
    },
  },
  {
    id: 'gaming',
    name: 'Gaming',
    icon: 'game',
    blurb: "Monitor's Game mode with fast response",
    variants: {
      day: { displayMode: 'game', brightness: 85, ...NEUTRAL },
      night: { displayMode: 'game', brightness: 45, ...NEUTRAL },
    },
  },
  {
    id: 'movie',
    name: 'Movie',
    icon: 'movie',
    blurb: "Monitor's Movie mode, cinema-like tone",
    variants: {
      day: { displayMode: 'movie', brightness: 70, ...NEUTRAL },
      night: { displayMode: 'movie', brightness: 30, ...NEUTRAL },
    },
  },
  {
    id: 'reading',
    name: 'Reading',
    icon: 'book',
    blurb: 'Warm, gentle light for documents',
    variants: {
      day: { colorPreset: '5000K', brightness: 45, ...NEUTRAL },
      night: { colorPreset: 'warmest', brightness: 15, ...NEUTRAL },
    },
  },
  {
    id: 'design',
    name: 'Photo & Design',
    icon: 'palette',
    blurb: 'sRGB colour at a calibrated brightness',
    variants: {
      day: { colorPreset: 'sRGB', brightness: 40, ...NEUTRAL },
      night: { colorPreset: 'sRGB', brightness: 25, ...NEUTRAL },
    },
  },
];

export function findMode(id, customModes = []) {
  return MODES.find((m) => m.id === id) ?? customModes.find((m) => m.id === id) ?? null;
}

/**
 * What the planner needs to know about the monitor.
 * @param caps   parsed capabilities (mccs.parseCapabilities)
 * @param values { [code]: {current, max} } – used for maxima
 */
export function monitorContext(caps, values = {}) {
  return {
    supports: (code) => caps.vcp.has(code),
    options: (code) => caps.vcp.get(code) ?? null,
    max: (code) => {
      const v = values[code];
      return v && typeof v.max === 'number' && v.max > 0 ? v.max : 100;
    },
  };
}

function allowedValue(ctx, code, value) {
  const list = ctx.options(code);
  return !list || list.length === 0 || list.includes(value);
}

/** Picks the 0x14 value closest to the requested colour. Returns null when nothing fits. */
export function resolveColorPreset(target, options) {
  const list = options && options.length ? options : DEFAULT_PRESETS;
  if (target === 'sRGB') {
    if (list.includes(0x01)) return 0x01;
    target = '6500K';
  }
  const temps = list.filter((v) => KELVIN[v] != null);
  if (!temps.length) return null;
  if (target === 'warmest') return temps.reduce((a, b) => (KELVIN[b] < KELVIN[a] ? b : a));
  const wanted = parseInt(String(target), 10);
  if (!Number.isFinite(wanted)) return null;
  // nearest temperature; on a tie prefer the warmer one
  return temps.reduce((best, v) => {
    const d = Math.abs(KELVIN[v] - wanted);
    const bd = Math.abs(KELVIN[best] - wanted);
    return d < bd || (d === bd && KELVIN[v] < KELVIN[best]) ? v : best;
  });
}

const percentOf = (pct, max) => Math.max(0, Math.min(max, Math.round((pct / 100) * max)));

/**
 * Turns a mode variant into an ordered list of writes for this monitor.
 * The preset (display mode or colour preset) goes first because on many monitors it
 * resets other values; brightness/contrast/sharpness follow.
 */
export function planMode(spec, ctx) {
  const writes = [];
  const skipped = [];
  const hasModes = ctx.supports(CODES.DISPLAY_MODE);
  const special = spec.displayMode && spec.displayMode !== 'standard';

  if (spec.displayMode) {
    const value = DISPLAY_MODE_VALUES[spec.displayMode];
    if (hasModes && value != null && allowedValue(ctx, CODES.DISPLAY_MODE, value)) {
      writes.push({ code: CODES.DISPLAY_MODE, value, label: `${DISPLAY_MODES[value]} mode`, settleMs: PRESET_SETTLE_MS });
    } else {
      skipped.push({ setting: 'displayMode', reason: `This monitor has no ${spec.displayMode} mode` });
    }
  }

  if (spec.colorPreset) {
    if (special) {
      skipped.push({ setting: 'colorPreset', reason: 'Colour is managed by the display mode' });
    } else if (!ctx.supports(CODES.COLOR_PRESET)) {
      skipped.push({ setting: 'colorPreset', reason: 'This monitor has no colour presets' });
    } else {
      const value = resolveColorPreset(spec.colorPreset, ctx.options(CODES.COLOR_PRESET));
      if (value == null) {
        skipped.push({ setting: 'colorPreset', reason: `No preset close to ${spec.colorPreset}` });
      } else {
        // Leave any Movie/Game mode first so the colour preset is not overridden by it.
        if (hasModes && !spec.displayMode && allowedValue(ctx, CODES.DISPLAY_MODE, 0x00)) {
          writes.push({ code: CODES.DISPLAY_MODE, value: 0x00, label: 'Standard mode', settleMs: PRESET_SETTLE_MS, implicit: true });
        }
        writes.push({ code: CODES.COLOR_PRESET, value, label: COLOR_PRESETS[value] ?? labelFor(CODES.COLOR_PRESET, value), settleMs: PRESET_SETTLE_MS });
      }
    }
  }

  for (const [key, code, name] of [
    ['brightness', CODES.BRIGHTNESS, 'Brightness'],
    ['contrast', CODES.CONTRAST, 'Contrast'],
    ['sharpness', CODES.SHARPNESS, 'Sharpness'],
  ]) {
    if (spec[key] == null) continue;
    if (!ctx.supports(code)) {
      skipped.push({ setting: key, reason: `This monitor has no ${name.toLowerCase()} control` });
      continue;
    }
    writes.push({ code, value: percentOf(spec[key], ctx.max(code)), label: `${name} ${spec[key]}%`, settleMs: VALUE_SETTLE_MS });
  }
  return { writes, skipped };
}

/** One-line summary of what a mode variant does on this monitor, e.g. "6500K · 60%". */
export function summarize(spec, ctx) {
  const { writes } = planMode(spec, ctx);
  const parts = [];
  for (const w of writes) {
    if (w.implicit) continue;
    if (w.code === CODES.DISPLAY_MODE) parts.push(DISPLAY_MODES[w.value]);
    else if (w.code === CODES.COLOR_PRESET) parts.push(COLOR_PRESETS[w.value] ?? labelFor(w.code, w.value));
    else if (w.code === CODES.BRIGHTNESS) parts.push(`${spec.brightness}% brightness`);
  }
  return parts.join(' · ');
}

/** Drops writes whose target already matches the monitor (each DDC write costs ~150 ms). */
export function skipUnchanged(writes, current) {
  return writes.filter((w) => current[w.code] !== w.value);
}

/** Codes a snapshot must capture so that a mode can be undone. */
export function codesTouched(plan) {
  return [...new Set(plan.writes.map((w) => w.code))];
}

/**
 * Plans writes that bring the monitor back to a snapshot { [code]: value }.
 * Shared by Undo and by custom (saved) modes.
 */
export function planRestore(snapshot, ctx) {
  const writes = [];
  const dm = snapshot[CODES.DISPLAY_MODE];
  const cp = snapshot[CODES.COLOR_PRESET];
  if (dm != null && ctx.supports(CODES.DISPLAY_MODE)) {
    writes.push({ code: CODES.DISPLAY_MODE, value: dm, label: `${DISPLAY_MODES[dm] ?? 'Display'} mode`, settleMs: PRESET_SETTLE_MS });
  }
  // In Movie/Game mode the colour preset only mirrors the display mode; writing it back would leave that mode.
  if (cp != null && ctx.supports(CODES.COLOR_PRESET) && (dm == null || dm === 0x00) && allowedValue(ctx, CODES.COLOR_PRESET, cp)) {
    writes.push({ code: CODES.COLOR_PRESET, value: cp, label: COLOR_PRESETS[cp] ?? labelFor(CODES.COLOR_PRESET, cp), settleMs: PRESET_SETTLE_MS });
  }
  const rest = Object.keys(snapshot)
    .map(Number)
    .filter((c) => c !== CODES.DISPLAY_MODE && c !== CODES.COLOR_PRESET && ctx.supports(c))
    .sort((a, b) => a - b);
  for (const code of rest) writes.push({ code, value: snapshot[code], label: labelFor(code, snapshot[code]), settleMs: VALUE_SETTLE_MS });
  return { writes, skipped: [] };
}

/** Codes captured when saving the current picture as a custom mode. */
export function customModeCodes(ctx, colorPresetValue) {
  const codes = [CODES.DISPLAY_MODE, CODES.COLOR_PRESET, CODES.BRIGHTNESS, CODES.CONTRAST, CODES.SHARPNESS];
  if (colorPresetValue >= 0x0b && colorPresetValue <= 0x0d) codes.push(0x16, 0x18, 0x1a); // user colour: keep RGB gains
  return codes.filter((c) => ctx.supports(c));
}
