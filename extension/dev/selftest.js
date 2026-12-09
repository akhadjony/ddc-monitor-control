// End-to-end self-test that runs inside the real Chrome extension. It clicks the real popup UI
// (loaded in a same-origin iframe), checks the monitor's actual values through the background
// worker, and restores the original picture at the end. Not shipped by the default installer.

const DC = 0xdc, CP = 0x14, BR = 0x10, CT = 0x12, SH = 0x87, INPUT = 0x60;
const stepsEl = document.getElementById('steps');
const summaryEl = document.getElementById('summary');
const frame = document.getElementById('ui');
let passed = 0, failed = 0;

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

function api(type, payload = {}) {
  return new Promise((resolve, reject) => {
    chrome.runtime.sendMessage({ type, ...payload }, (res) => {
      if (chrome.runtime.lastError) return reject(new Error(chrome.runtime.lastError.message));
      res?.ok ? resolve(res.result) : reject(new Error(res?.error?.message ?? 'no response'));
    });
  });
}

async function waitFor(fn, what, timeout = 15000) {
  const start = Date.now();
  for (;;) {
    let v;
    try {
      v = fn();
    } catch {
      v = null;
    }
    if (v) return v;
    if (Date.now() - start > timeout) throw new Error(`timed out waiting for ${what}`);
    await sleep(100);
  }
}

async function step(name, fn) {
  const li = document.createElement('li');
  li.textContent = `${name} …`;
  stepsEl.append(li);
  const t = Date.now();
  try {
    const detail = await fn();
    passed++;
    li.className = 'pass';
    li.textContent = `✔ ${name}`;
    const d = document.createElement('div');
    d.className = 'd';
    d.textContent = `${detail ?? ''}${detail ? ' · ' : ''}${Date.now() - t} ms`;
    li.append(d);
  } catch (e) {
    failed++;
    li.className = 'fail';
    li.textContent = `✖ ${name}: ${e.message}`;
  }
}

function assert(cond, msg) {
  if (!cond) throw new Error(msg);
}

const doc = () => frame.contentDocument;
const $ = (sel) => doc().querySelector(sel);

let key;
async function values(codes) {
  const { values } = await api('getValues', { displayKey: key, codes });
  return Object.fromEntries(codes.map((c) => [c, values[c]?.current]));
}

function setSelect(sel, value) {
  sel.value = String(value);
  sel.dispatchEvent(new Event('change', { bubbles: true }));
}

function variantButton(mode, variant) {
  return $(`[data-mode="${mode}"] .variant:nth-child(${variant === 'day' ? 1 : 2})`);
}

async function applyFromUi(mode, variant, label) {
  const btn = await waitFor(() => { const b = variantButton(mode, variant); return b && !b.disabled && b; }, `${mode} ${variant} button`);
  btn.click();
  const res = await waitFor(() => { const r = $('.result'); return r && !$('.variant.working') && r.textContent.includes(label) && r; }, `"${label}" result`);
  return res.textContent.trim();
}

async function openTab(id) {
  (await waitFor(() => $(`#tab-${id}`), `${id} tab`)).click();
  await waitFor(() => $(`#tab-${id}`).getAttribute('aria-selected') === 'true', `${id} tab selected`);
}

async function run() {
  let original;
  await step('Background finds the monitor over DDC/CI', async () => {
    const s = await api('getState', { refresh: true });
    assert(s.status === 'ok', `status ${s.status} ${JSON.stringify(s.error ?? null)}`);
    key = s.display.key;
    original = await values([DC, CP, BR, CT, SH]);
    return `${s.display.name} · ${key} · original ${JSON.stringify(original)}`;
  });
  if (!key) return finish();

  await step('Popup UI loads and shows the monitor', async () => {
    try { localStorage.setItem('tab', 'modes'); } catch { /* ignore */ }
    frame.src = '../popup.html?view=tab';
    await waitFor(() => doc()?.getElementById('monitor-sub')?.textContent.includes('DDC/CI connected'), 'connected header');
    const name = $('#monitor-name').textContent;
    assert(name === 'DELL U3425WE', `name ${name}`);
    return `${name} — ${$('#monitor-sub').textContent}`;
  });

  await step('Modes tab lists 5 modes with Day/Night summaries', async () => {
    await waitFor(() => doc().querySelectorAll('.mode').length === 5, 'mode cards');
    const sums = [...doc().querySelectorAll('.mode')].map((m) => `${m.querySelector('.mode-name').textContent}: ${[...m.querySelectorAll('.v-sum')].map((s) => s.textContent).join(' / ')}`);
    assert(sums.every((s) => s.includes('%')), 'missing summaries');
    return sums.join(' | ');
  });

  await step('Click Coding · Night → monitor gets 5000K, brightness 25', async () => {
    const text = await applyFromUi('coding', 'night', 'Coding · Night applied');
    const v = await values([DC, CP, BR]);
    assert(v[DC] === 0 && v[CP] === 0x04 && v[BR] === 25, JSON.stringify(v));
    assert(variantButton('coding', 'night').classList.contains('on'), 'button not highlighted');
    return `${text} · monitor ${JSON.stringify(v)}`;
  });

  await step('Click Gaming · Day → monitor Game mode, brightness 85', async () => {
    const text = await applyFromUi('gaming', 'day', 'Gaming · Day applied');
    const v = await values([DC, CP, BR]);
    assert(v[DC] === 5 && v[BR] === 85, JSON.stringify(v));
    return `${text} · monitor ${JSON.stringify(v)}`;
  });

  await step('Undo restores Coding · Night', async () => {
    const btn = await waitFor(() => [...doc().querySelectorAll('button')].find((b) => b.textContent.includes('Undo last mode change') && !b.disabled), 'undo button');
    btn.click();
    await waitFor(() => $('.result')?.textContent.includes('Previous picture settings restored'), 'undo result');
    const v = await values([DC, CP, BR]);
    assert(v[DC] === 0 && v[CP] === 0x04 && v[BR] === 25, JSON.stringify(v));
    return `monitor ${JSON.stringify(v)}`;
  });

  await step('Picture tab: brightness slider changes the monitor', async () => {
    await openTab('picture');
    const slider = await waitFor(() => { const s = $('input[type=range][data-code="16"]'); return s && !s.disabled && s; }, 'brightness slider');
    slider.dispatchEvent(new PointerEvent('pointerdown', { bubbles: true }));
    for (const v of [30, 35, 40]) {
      slider.value = String(v);
      slider.dispatchEvent(new Event('input', { bubbles: true }));
      await sleep(60);
    }
    slider.dispatchEvent(new PointerEvent('pointerup', { bubbles: true }));
    slider.dispatchEvent(new Event('change', { bubbles: true }));
    await sleep(600);
    const v = await values([BR]);
    const label = slider.closest('.ctl').querySelector('.val').textContent;
    assert(v[BR] === 40 && label === '40', `monitor ${v[BR]}, label ${label}`);
    return 'dragged 30→35→40, monitor reads 40';
  });

  await step('Display mode → Movie; colour preset explains it is managed', async () => {
    const sel = await waitFor(() => { const s = $('select[data-code="220"]'); return s && !s.disabled && s; }, 'display mode select');
    setSelect(sel, 3);
    await waitFor(() => $('select[data-code="20"]')?.closest('.ctl')?.querySelector('.ctl-hint')?.textContent.includes('Set by Movie mode'), 'preset hint', 20000);
    const v = await values([DC, CP]);
    assert(v[DC] === 3 && v[CP] === 0x0c, JSON.stringify(v));
    return `monitor ${JSON.stringify(v)}`;
  });

  await step('Colour preset → 6500K switches back to Standard', async () => {
    const sel = await waitFor(() => { const s = $('select[data-code="20"]'); return s && !s.disabled && s; }, 'colour preset select');
    setSelect(sel, 5);
    await waitFor(() => $('select[data-code="220"]')?.value === '0', 'display mode reads Standard', 20000);
    const v = await values([DC, CP]);
    assert(v[DC] === 0 && v[CP] === 5, JSON.stringify(v));
    return `monitor ${JSON.stringify(v)}`;
  });

  await step('System tab: input switch asks first; Cancel changes nothing', async () => {
    await openTab('system');
    const sel = await waitFor(() => { const s = $('select[data-code="96"]'); return s && !s.disabled && s; }, 'input select');
    const before = sel.value;
    const inputBefore = (await values([INPUT]))[INPUT];
    setSelect(sel, 0x11);
    const dlg = await waitFor(() => $('#confirm[open]'), 'confirmation dialog');
    const title = $('#confirm-title').textContent;
    $('#confirm-cancel').click();
    await waitFor(() => !$('#confirm[open]') && sel.value === before, 'dialog closed and select reverted');
    const inputAfter = (await values([INPUT]))[INPUT];
    assert(inputAfter === inputBefore, `input changed ${inputBefore}→${inputAfter}`);
    assert(dlg, 'no dialog');
    return `dialog "${title}" · input still ${$('select[data-code="96"]').selectedOptions[0].textContent}`;
  });

  await step('Advanced tab: Dell codes are read-only until Expert mode', async () => {
    await openTab('advanced');
    await waitFor(() => [...doc().querySelectorAll('[data-group="advanced"] .ctl .val')].every((v) => v.textContent !== '…'), 'advanced values', 30000);
    const rows = doc().querySelectorAll('[data-group="advanced"] .ctl');
    assert(rows.length >= 15, `only ${rows.length} rows`);
    assert(!doc().querySelector('[data-group="advanced"] form'), 'write form visible without expert mode');
    const e9 = [...rows].find((r) => r.textContent.includes('0xE9'));
    return `${rows.length} codes · ${e9?.querySelector('.ctl-hint')?.textContent.slice(0, 60)}…`;
  });

  await step('Info tab shows live readings', async () => {
    await openTab('info');
    const text = await waitFor(() => { const t = doc().getElementById('panel')?.textContent ?? ''; return /Refresh rate\d+\.\d+ Hz/.test(t) && t; }, 'refresh rate', 20000);
    const hz = text.match(/Refresh rate(\d+\.\d+ Hz)/)[1];
    const fw = text.match(/Firmware level([0-9A-F.]+)/)?.[1];
    assert(text.includes('U3425WE'), 'model missing');
    return `refresh ${hz} · firmware ${fw}`;
  });

  await step('Save current picture as a custom mode, then apply it', async () => {
    await openTab('modes');
    (await waitFor(() => [...doc().querySelectorAll('button')].find((b) => b.textContent.includes('Save current picture')), 'save button')).click();
    const input = await waitFor(() => $('input[name=name]'), 'name input');
    input.value = 'Self-test mode';
    input.closest('form').requestSubmit();
    const item = await waitFor(() => [...doc().querySelectorAll('.custom-item')].find((i) => i.textContent.includes('Self-test mode')), 'custom item');
    const summary = item.querySelector('.sm').textContent;
    await api('setValue', { displayKey: key, code: BR, value: 70, verify: true });
    item.querySelector('button').click();
    await waitFor(() => $('.result')?.textContent.includes('Self-test mode applied'), 'custom applied');
    const v = await values([BR, CP]);
    assert(v[BR] === 40 && v[CP] === 5, JSON.stringify(v));
    const again = [...doc().querySelectorAll('.custom-item')].find((i) => i.textContent.includes('Self-test mode'));
    again.querySelector('button[aria-label^="Delete"]').click();
    await waitFor(() => ![...doc().querySelectorAll('.custom-item')].some((i) => i.textContent.includes('Self-test mode')), 'deleted');
    return `saved "${summary}", brightness 70 → applied → ${v[BR]}, then deleted`;
  });

  await step('Auto day/night toggle shows the schedule and saves', async () => {
    const toggle = await waitFor(() => $('input[aria-label="Auto day / night"]'), 'auto toggle');
    toggle.click();
    await waitFor(() => doc().querySelectorAll('.times input[type=time]').length === 2, 'time inputs');
    let s = await api('getState');
    assert(s.settings.auto.enabled === true, 'not saved as enabled');
    const times = [...doc().querySelectorAll('.times input')].map((i) => i.value).join(' / ');
    $('input[aria-label="Auto day / night"]').click(); // turn it back off
    await waitFor(() => doc().querySelectorAll('.times input').length === 0, 'times hidden');
    s = await api('getState');
    assert(s.settings.auto.enabled === false, 'not saved as disabled');
    return `on (${times}) → off`;
  });

  await step('Restore the original picture', async () => {
    await api('setValue', { displayKey: key, code: DC, value: original[DC], verify: true });
    await sleep(500);
    if (original[DC] === 0) {
      await api('setValue', { displayKey: key, code: CP, value: original[CP], verify: true });
      await sleep(500);
    }
    for (const c of [BR, CT, SH]) await api('setValue', { displayKey: key, code: c, value: original[c], verify: true });
    const v = await values([DC, CP, BR, CT, SH]);
    assert(JSON.stringify(v) === JSON.stringify(original), `${JSON.stringify(v)} vs ${JSON.stringify(original)}`);
    frame.contentWindow.location.reload();
    return `monitor ${JSON.stringify(v)}`;
  });

  finish();
}

function finish() {
  const total = passed + failed;
  summaryEl.textContent = failed ? `${failed} of ${total} steps failed` : `All ${total} steps passed`;
  summaryEl.className = failed ? 'fail' : 'pass';
  document.title = failed ? `SELFTEST FAIL ${passed}/${total}` : `SELFTEST PASS ${passed}/${total}`;
}

run().catch((e) => {
  failed++;
  summaryEl.textContent = `Self-test crashed: ${e.message}`;
  summaryEl.className = 'fail';
});
