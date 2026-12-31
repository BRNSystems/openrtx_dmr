// SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Scripts on the radio (docs/specs/automation.md): list, run, edit, output,
// and a console, which runs each line as a script of its own.

import { bytesOf, textOf } from '../hostlink.js';
import { h, ask, dataTable, download, parts, pickFiles, sleep } from '../ui.js';

export const id = 'scripts';
export const title = 'Scripts';

const DIR = '/scripts', SUFFIX = '.rtx', CONSOLE = 'console';
const KEYWORDS = /^(SET|IF|WHILE|LOOP|DELAY|WAIT|TRY|ECHO|LOG|NOTIFY|BEEP|LED|STOP|CALL)\b/;
const NAME = /^[A-Za-z0-9_-][A-Za-z0-9_. -]{0,22}$/;
const pathOf = (name) => `${DIR}/${name}${SUFFIX}`;

/** The script that runs one line of the console and says how it went. */
export function consoleScript(line) {
  const l = line.trim();
  if (/^\$/.test(l)) return `ECHO ${l}\n`;
  if (KEYWORDS.test(l)) return `${l}\n`;
  return `IF ${l}\nECHO ok\nELSE\nECHO failed: $error\nEND\n`;
}

export function init(root, app) {
  let position = 0, visible = false, timer = null, polling = false, startedHere = new Set(), history = [], at = 0;
  const text = h('pre', { class: 'log', tabindex: 0, 'aria-label': 'Output of the scripts' });
  const status = h('p', { class: 'muted' });

  const add = (t) => {
    const end = text.scrollTop + text.clientHeight >= text.scrollHeight - 4;
    text.textContent = (text.textContent + t).slice(-40000);
    if (end) text.scrollTop = text.scrollHeight;
  };
  async function poll() {
    if (!app.link || polling) return;
    polling = true;
    try {
      for (;;) {
        const r = await app.link.scriptOutput(position);
        position = r.position;
        if (!r.text) break;
        add(r.text);
      }
    } catch (e) { /* the list shows it */ }
    polling = false;
  }

  // -- List --------------------------------------------------------------------------
  const body = h('div', { class: 'card' });
  const listPart = h('div', {}, h('div', { class: 'row' }, h('button', { onclick: list }, 'Refresh'),
    h('button', { onclick: () => edit('', '') }, 'New'), h('button', { onclick: upload }, 'Add files...'),
    h('button', { onclick: () => act(() => app.link.scriptStop()) }, 'Stop all'),
    h('button', { onclick: () => act(() => app.link.scriptClear()), title: 'Let scripts start at power-on again after a crash' }, 'Forget the crash')), body);

  const act = async (fn) => { if (app.link) { await app.run(fn); list(); } };
  async function list() {
    if (!app.link) return;
    await app.run(async () => {
      const st = await app.link.scriptStatus(), scripts = await app.link.scriptList();
      status.textContent = `${st.running} running. Start at power-on: ${st.boot ? 'on' : 'off'}. Scripts ${st.tx ? 'may transmit on this radio: starting one needs "Allow transmit"' : 'may not transmit (setting script_tx)'}.` +
        (st.crashed ? ' Off after a crash.' : '');
      body.replaceChildren(dataTable(['Name', 'State', 'At power-on', ''], scripts.map((s) => [s.name, s.running ? 'running' : '',
        h('input', { type: 'checkbox', checked: s.autostart, 'aria-label': `Start ${s.name} at power-on`,
          onchange: (e) => act(() => app.link.scriptAutostart(s.name, e.target.checked)) }),
        h('div', { class: 'row' },
          s.running ? h('button', { onclick: () => act(() => app.link.scriptStop(s.name)) }, 'Stop')
            : h('button', { class: st.tx ? 'tx' : 'primary', onclick: () => start(s.name) }, 'Start'),
          h('button', { onclick: () => app.run(async () => edit(s.name, textOf(await app.link.fsRead(pathOf(s.name))))) }, 'Edit'),
          h('button', { onclick: () => showLog(s.name) }, 'Log'),
          h('button', { class: 'danger', onclick: async () => {
            if (await ask('Delete the script?', s.name, 'Delete', true)) act(() => app.link.fsRemove(pathOf(s.name)));
          } }, 'Delete'))]), 'No scripts on the radio.'));
    });
  }
  const start = (name) => act(async () => { await app.link.scriptStart(name); startedHere.add(name); setTimeout(list, 1000); });
  async function showLog(name) {
    await app.run(async () => {
      const data = await app.link.fsReadOrNull(`${DIR}/log/${name}.log`);
      add(data ? `\n--- log of ${name}\n${textOf(data.subarray(-8000))}\n` : `\n--- ${name} wrote no log\n`);
      text.scrollTop = text.scrollHeight;
    });
  }
  async function upload() {
    if (!app.link) return;
    for (const f of await pickFiles('.rtx,.txt', true)) {
      const name = f.name.replace(/\.[^.]*$/, '');
      if (!NAME.test(name)) { app.toast(`${name}: a name has up to 23 letters and digits`, true); continue; }
      await app.run(async () => {
        await app.link.fsStore(pathOf(name), bytesOf((await f.text()).replace(/\r\n/g, '\n')));
        await app.link.scriptCheck(name);
        app.toast(`${name}: no mistakes`);
      });
    }
    list();
  }

  // -- Editor ------------------------------------------------------------------------------
  const nameIn = h('input', { placeholder: 'name', maxlength: 23, 'aria-label': 'Name of the script' });
  const code = h('textarea', { class: 'code', spellcheck: 'false', 'aria-label': 'Script' });
  const found = h('p', { role: 'status' });
  const editPart = h('div', {}, h('div', { class: 'row' }, nameIn,
    h('button', { class: 'primary', onclick: () => save(false) }, 'Save and check'), h('button', { onclick: () => save(true) }, 'Save and start'),
    h('button', { onclick: () => download(`${nameIn.value || 'script'}${SUFFIX}`, code.value, 'text/plain') }, 'Save here')), found, code);
  function edit(name, source) {
    nameIn.value = name; code.value = source; found.textContent = '';
    tabs.select('edit');
    (name ? code : nameIn).focus();
  }
  async function save(run) {
    const name = nameIn.value.trim();
    if (!NAME.test(name)) { app.toast('A name has up to 23 letters and digits', true); return; }
    if (!app.link) return;
    try {
      await app.link.fsStore(pathOf(name), bytesOf(code.value.replace(/\r\n/g, '\n')));
      await app.link.scriptCheck(name);
      found.textContent = 'No mistakes.';
      found.className = 'muted';
    } catch (e) {
      found.textContent = e.message;
      found.className = 'warn';
      const m = /^line (\d+)/.exec(e.message);
      if (m) {
        const lines = code.value.split('\n'), from = lines.slice(0, m[1] - 1).join('\n').length + (m[1] > 1 ? 1 : 0);
        code.focus();
        code.setSelectionRange(from, from + (lines[m[1] - 1] || '').length);
      }
      return;
    }
    if (run) await start(name);
  }

  // -- Console --------------------------------------------------------------------------------
  const lineIn = h('input', { class: 'mono grow', placeholder: 'Command, as: freq 145.5, mode fm, $rssi', spellcheck: 'false', autocomplete: 'off', 'aria-label': 'Command',
    onkeydown: (e) => {
      if (e.key === 'Enter') runLine();
      const step = { ArrowUp: -1, ArrowDown: 1 }[e.key];
      if (!step) return;
      e.preventDefault();
      at = Math.max(0, Math.min(history.length, at + step));
      lineIn.value = history[at] || '';
    } });
  const consolePart = h('div', {}, h('div', { class: 'row' }, lineIn, h('button', { class: 'primary', onclick: runLine }, 'Run')),
    h('p', { class: 'muted' }, 'A line runs on the radio as a script (console.rtx), with the commands of docs/guide/scripts.md: ',
      h('code', {}, 'help'), ' lists them. ', h('code', {}, '$freq'), ' shows a value. What transmits needs the radio\'s setting script_tx and the switch above.'));
  async function runLine() {
    const line = lineIn.value.trim();
    if (!line || !app.link) return;
    if (line === 'help') { add('> help\nfreq mode power bandwidth squelch dmr dmr-call channel scan dual scope fox rec config profile xfer-cancel ping\nBEEP LED NOTIFY LOG ECHO SET ...\nsms rtty pocsag aprs m17 cw hell dtmf selcall ptt sstv-send xfer-send (transmit)\n'); lineIn.value = ''; return; }
    history = [...history.filter((l) => l !== line), line].slice(-50);
    at = history.length;
    lineIn.value = '';
    add(`> ${line}\n`);
    try {
      try { await app.link.scriptStop(CONSOLE); } catch (e) { /* not running */ }
      await app.link.fsStore(pathOf(CONSOLE), bytesOf(consoleScript(line)));
      await app.link.scriptStart(CONSOLE);
      startedHere.add(CONSOLE);
      for (let i = 0; i < 6; i++) { await poll(); await sleep(150); }
    } catch (e) { add(`${e.message}\n`); }
  }

  const tabs = parts([{ id: 'list', title: 'On the radio', el: listPart }, { id: 'edit', title: 'Editor', el: editPart },
    { id: 'console', title: 'Console', el: consolePart }], (which) => { if (which === 'list') list(); if (which === 'console') lineIn.focus(); });
  root.append(h('h2', {}, 'Scripts'), status, tabs.bar, listPart, editPart, consolePart,
    h('h3', {}, 'Output'), text, h('div', { class: 'row' }, h('button', { onclick: () => { text.textContent = ''; } }, 'Clear')));

  // Without the switch nothing started here goes on, if it may transmit
  app.on('allow', (on) => {
    if (on || !app.link || !startedHere.size) return;
    app.run(async () => {
      if (!(await app.link.scriptStatus()).tx) return;
      const running = (await app.link.scriptList()).filter((s) => s.running && startedHere.has(s.name));
      for (const s of running) await app.link.scriptStop(s.name);
      startedHere = new Set();
      if (visible) list();
    });
  });
  app.on('disconnect', () => { position = 0; startedHere = new Set(); });
  return {
    show() { visible = true; if (app.link) { list(); poll(); } timer = setInterval(poll, 1000); },
    hide() { visible = false; clearInterval(timer); },
  };
}
