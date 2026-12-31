// SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The shell: connection, view tabs, status polling, PTT, toasts.

import { Link, LinkError, EVENTS, MODE_NAMES, PTT_KEEPALIVE_MS } from './hostlink.js';
import {
  SerialTransport, WebSocketTransport, hasWebSerial, bridgeInfo, bridgeUrl,
} from './transport.js';
import { h, ask, mhz, pairs } from './ui.js';
import * as dashboard from './views/dashboard.js';
import * as screen from './views/screen.js';
import * as messages from './views/messages.js';
import * as codeplug from './views/codeplug.js';
import * as heard from './views/heard.js';
import * as receive from './views/receive.js';
import * as pictures from './views/pictures.js';
import * as recordings from './views/recordings.js';
import * as scripts from './views/scripts.js';
import * as satellites from './views/satellites.js';
import * as files from './views/files.js';
import * as transfer from './views/transfer.js';
import * as settings from './views/settings.js';
import * as audio from './views/audio.js';
import * as service from './views/service.js';

const VIEWS = [dashboard, screen, messages, codeplug, heard, receive, pictures,
  recordings, scripts, satellites, files, transfer, settings, audio, service];

export const app = {
  link: null,
  status: null,
  info: null,
  bridge: null,
  txAllowed: false,
  views: [],
  current: null,
  handlers: { connect: [], disconnect: [], status: [], bridge: [], allow: [] },
  eventWants: new Map(),

  on(name, fn) { this.handlers[name].push(fn); },
  emit(name, ...args) {
    for (const fn of this.handlers[name]) {
      try { fn(...args); } catch (err) { console.error(err); }
    }
  },

  toast(message, isError = false) {
    const t = h('div', { class: 'toast' + (isError ? ' err' : '') }, message);
    document.getElementById('toasts').append(t);
    setTimeout(() => t.remove(), isError ? 7000 : 3500);
  },

  /** Run fn, show a failure as a toast. */
  async run(fn) {
    try {
      return await fn();
    } catch (err) {
      console.error(err);
      this.toast(err instanceof LinkError ? `Radio: ${err.message}` : String(err.message || err), true);
      return undefined;
    }
  },

  /**
   * Show what is about to go out and ask. rows: [[name, value]] of what and to
   * whom; the frequency, mode and power are read from the radio now. mode is
   * the one the radio changes to for it, when it does.
   */
  async confirmTx(title, rows, mode = null) {
    if (!this.link) { this.toast('Not connected', true); return false; }
    if (!this.txAllowed) {
      this.toast('Turn on "Allow transmit" at the top first: this goes on the air.', true);
      return false;
    }
    const st = await this.run(() => this.link.status());
    if (!st) return false;
    return ask(title, [pairs([...rows,
      ['Frequency', `${mhz(st.tx + (st.converter || 0))} MHz`],
      ['Mode', mode || MODE_NAMES[st.mode] || String(st.mode)],
      ['Power', st.power >= 1000 ? `${st.power / 1000} W` : `${st.power} mW`]]),
    st.op === 2 ? 'The radio is transmitting now.' : 'Listen first that the channel is free.'], 'Transmit', true);
  },

  /** Views ask for the events they need; the union is sent to the radio. */
  async wantEvents(owner, mask) {
    if (mask) this.eventWants.set(owner, mask);
    else this.eventWants.delete(owner);
    if (!this.link) return;
    let all = 0;
    for (const m of this.eventWants.values()) all |= m;
    await this.run(() => this.link.setEvents(all));
    if (all & EVENTS.SCREEN) await this.run(() => this.link.requestScreen());
  },

  async connectWith(transport) {
    const link = new Link(transport);
    this.link = link;
    link.txAllowed = () => this.txAllowed;
    link.onClose = () => this.disconnected();
    try {
      this.info = await link.ping();
    } catch (err) {
      this.link = null;
      await link.close();
      throw err;
    }
    this.setConn(true);
    this.emit('connect', link);
    this.views.find((v) => v.id === this.current)?.show?.();
    await this.wantEvents('', 0);
    this.pollStatus();
  },

  async connectSerial() {
    await this.run(async () => this.connectWith(await SerialTransport.open()));
  },

  async connectBridge() {
    await this.run(async () => {
      let transport;
      try {
        transport = await WebSocketTransport.open(bridgeUrl());
      } catch (err) {
        const info = await bridgeInfo();   // The bridge knows why
        throw info?.error ? new Error(`Bridge: ${info.error}`) : err;
      }
      await this.connectWith(transport);
    });
  },

  async disconnect() {
    if (!this.link) return;
    const link = this.link;
    try { await ptt.release(); await link.setEvents(0); } catch (e) { /* gone */ }
    await link.close();
    this.disconnected();
  },

  disconnected() {
    if (!this.link) return;
    this.link = null;
    this.status = null;
    ptt.forget();
    this.setConn(false);
    this.emit('disconnect');
  },

  setConn(on) {
    const el = document.getElementById('conn');
    el.className = 'pill ' + (on ? 'on' : 'off');
    el.textContent = on ? `${this.info.name} v${this.info.version}` : 'disconnected';
  },

  async pollStatus() {
    const link = this.link;
    while (this.link === link && link) {
      try {
        this.status = await link.status();
        this.emit('status', this.status);
      } catch (err) {
        if (this.link !== link) return;
      }
      await new Promise((r) => setTimeout(r, this.current === 'dashboard' ? 400 : 1500));
    }
  },
};

// -- PTT -----------------------------------------------------------------------

/**
 * The PC's PTT with a keepalive, released by whoever holds it, on blur,
 * on page hide and on disconnect. The radio lets go by itself after 2 s
 * without news.
 */
export const ptt = {
  owner: null,
  timer: null,

  get held() { return this.owner !== null; },

  async hold(owner) {
    if (!app.txAllowed || !app.link || this.owner) return false;
    this.owner = owner;
    const ok = await app.run(() => app.link.ptt(true));
    if (ok === undefined) { this.owner = null; return false; }
    this.timer = setInterval(() => {
      app.link?.ptt(true).catch(() => {});
    }, PTT_KEEPALIVE_MS);
    this.paint();
    return true;
  },

  async release(owner) {
    if (this.owner === null || (owner !== undefined && owner !== this.owner)) return;
    clearInterval(this.timer);
    const was = this.owner;
    this.owner = null;
    this.paint();
    if (app.link) {
      for (let i = 0; i < 3; i++) {
        try { await app.link.ptt(false); break; } catch (e) { /* retry */ }
      }
    }
    this.onReleased?.(was);
  },

  forget() {
    clearInterval(this.timer);
    this.owner = null;
    this.paint();
  },

  paint() {
    document.getElementById('ptt').classList.toggle('active', this.held);
  },
};

app.ptt = ptt;

function setupHeader() {
  const allow = document.getElementById('allow-tx');
  const btn = document.getElementById('ptt');
  allow.checked = false;
  allow.addEventListener('change', () => {
    app.txAllowed = allow.checked;
    btn.hidden = !app.txAllowed;
    document.body.classList.toggle('tx-allowed', app.txAllowed);
    if (!app.txAllowed) ptt.release();
    app.emit('allow', app.txAllowed);
    app.emit('status', app.status);
  });
  btn.addEventListener('pointerdown', (e) => {
    btn.setPointerCapture(e.pointerId);
    ptt.hold('button');
  });
  for (const ev of ['pointerup', 'pointercancel', 'lostpointercapture']) {
    btn.addEventListener(ev, () => ptt.release('button'));
  }
  window.addEventListener('blur', () => ptt.release());
  document.addEventListener('visibilitychange', () => { if (document.hidden) ptt.release(); });
  window.addEventListener('pagehide', () => { ptt.release(); });
  document.getElementById('theme').addEventListener('click', () => {
    const root = document.documentElement;
    const dark = matchMedia('(prefers-color-scheme: dark)').matches;
    const cur = root.dataset.theme || (dark ? 'dark' : 'light');
    root.dataset.theme = cur === 'dark' ? 'light' : 'dark';
    try { localStorage.setItem('theme', root.dataset.theme); } catch (e) { /* private */ }
  });
  try {
    const t = localStorage.getItem('theme');
    if (t) document.documentElement.dataset.theme = t;
  } catch (e) { /* private */ }
}

function setupViews() {
  const tabs = document.getElementById('tabs');
  const main = document.getElementById('views');
  for (const v of VIEWS) {
    const root = h('section', { class: 'view', id: 'view-' + v.id, role: 'tabpanel',
      'aria-labelledby': 'tab-' + v.id });
    main.append(root);
    const api = v.init(root, app) || {};
    const view = { id: v.id, root, show: api.show || v.show, hide: api.hide || v.hide };
    app.views.push(view);
    const tab = h('button', { role: 'tab', id: 'tab-' + v.id, 'aria-controls': 'view-' + v.id,
      'aria-selected': 'false', onclick: () => select(v.id) }, v.title);
    view.tab = tab;
    tabs.append(tab);
  }
  tabs.addEventListener('keydown', (e) => {
    const at = app.views.findIndex((v) => v.id === app.current), n = app.views.length;
    const to = { ArrowRight: (at + 1) % n, ArrowLeft: (at + n - 1) % n, Home: 0, End: n - 1 }[e.key];
    if (to === undefined) return;
    e.preventDefault();
    select(app.views[to].id);
    app.views[to].tab.focus();
  });
  window.addEventListener('hashchange', () => {
    const id = location.hash.slice(1);
    if (app.views.some((v) => v.id === id)) select(id);
  });
  const first = location.hash.slice(1);
  select(app.views.some((v) => v.id === first) ? first : 'dashboard');
}

function select(id) {
  for (const v of app.views) {
    const on = v.id === id;
    v.root.classList.toggle('active', on);
    v.tab.setAttribute('aria-selected', String(on));
    v.tab.tabIndex = on ? 0 : -1;
    if (on) v.tab.scrollIntoView({ block: 'nearest', inline: 'nearest' });
    if (on && app.current !== id) v.show?.();
    if (!on && app.current === v.id) v.hide?.();
  }
  app.current = id;
  history.replaceState(null, '', '#' + id);
}

app.select = select;

setupHeader();
setupViews();
app.bridge = await bridgeInfo();
if (app.bridge) app.emit('bridge', app.bridge);
window.app = app;   // for the console and the tests
if (app.bridge) app.connectBridge();
