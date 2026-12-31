// SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Text messages of every kind: the inbox, sending, contacts, quick texts.

import { EVT, EVENTS, MODE_NAMES, textOf, bytesOf, unpack } from '../hostlink.js';
import {
  KINDS, ADDRESS_HINT, INBOX_DIR, MSG_CONTACTS, MSG_QUICK, FLAG, BROADCAST, WEATHER, FLEX, RECEIVED,
  kindOf, plainText, messageProblem, buildMessage, parseInbox, parseContacts, parseQuick,
  contactName, peerOf,
} from '../messages.js';
import { fileTable, checks } from '../table.js';
import { h, ask, when, parts } from '../ui.js';

export const id = 'messages';
export const title = 'Messages';

export function init(root, app) {
  const sectors = new Map();   // file name -> its messages
  // The radio keeps what is sent from its own menu; what goes out from here is
  // listed until the page is closed
  const sentHere = [];
  let contacts = [], quick = [], loaded = false, busy = false, again = false;

  // -- Inbox -----------------------------------------------------------------------
  const kindFilter = h('select', { 'aria-label': 'Kind', onchange: paintInbox },
    h('option', { value: '' }, 'All kinds'),
    [...KINDS, ...RECEIVED].filter((k) => k.to !== 'none').map((k) => h('option', { value: k.id }, k.name)));
  const boxFilter = h('select', { 'aria-label': 'Inbox or sent', onchange: paintInbox },
    [['', 'Received and sent'], ['in', 'Received'], ['out', 'Sent']].map(([v, t]) => h('option', { value: v }, t)));
  const search = h('input', { type: 'search', placeholder: 'Search', 'aria-label': 'Search messages', oninput: paintInbox });
  const list = h('div', { class: 'card' });
  const inbox = h('div', {},
    h('div', { class: 'row' }, boxFilter, kindFilter, search,
      h('button', { onclick: () => loadInbox(true) }, 'Refresh'),
      h('button', { class: 'danger', onclick: clearInbox }, 'Delete all')),
    list);

  /** all: every file, else only new ones and the one written last. */
  async function loadInbox(all) {
    if (!app.link) return;
    if (busy) { again = true; return; }
    busy = true;
    await app.run(async () => {
      const files = (await app.link.fsListOrEmpty(INBOX_DIR)).filter((e) => /^[0-9A-F]{2}$/.test(e.name));
      for (const name of sectors.keys()) if (!files.some((f) => f.name === name)) sectors.delete(name);
      const newest = [...sectors].reduce((best, [name, m]) => {
        const last = Math.max(0, ...m.map((x) => x.sequence));
        return last > best[1] ? [name, last] : best;
      }, ['', 0])[0];
      for (const f of files) {
        if (!all && sectors.has(f.name) && f.name !== newest) continue;
        sectors.set(f.name, parseInbox(await app.link.fsRead(`${INBOX_DIR}/${f.name}`)));
      }
    });
    busy = false;
    paintInbox();
    if (again) { again = false; loadInbox(false); }
  }

  function paintInbox() {
    const q = search.value.trim().toLowerCase();
    const shown = [...sentHere, ...[...sectors.values()].flat().sort((a, b) => b.sequence - a.sequence)]
      .filter((m) => !kindFilter.value || m.transport === Number(kindFilter.value))
      .filter((m) => !boxFilter.value || !!(m.flags & FLAG.SENT) === (boxFilter.value === 'out'))
      .filter((m) => !q || `${m.text} ${peerOf(m)} ${contactName(contacts, m.transport, peerOf(m))}`.toLowerCase().includes(q));
    list.replaceChildren(...(shown.length ? shown.slice(0, 300).map(row)
      : [h('p', { class: 'muted' }, sectors.size || sentHere.length ? 'No message like that.' : 'No messages on the radio.')]));
  }

  function row(m) {
    const kind = kindOf(m.transport), sent = !!(m.flags & FLAG.SENT), peer = peerOf(m);
    const name = contactName(contacts, m.transport, peer);
    const who = peer === String(BROADCAST) ? 'everybody' : (name ? `${name} (${peer})` : peer || 'unknown');
    // A page says to which RIC it went, not who sent it
    const line = m.transport === WEATHER.id ? '' : (sent || m.transport === 2 || m.transport === FLEX.id ? `to ${who}` : `from ${who}`);
    const notes = [sent ? m.delivery : null, m.flags & FLAG.ENCRYPTED ? 'encrypted' : null,
      m.flags & FLAG.UNREADABLE ? 'could not be read: other key?' : null,
      m.flags & FLAG.REPLAYED ? 'repeated: maybe a copy sent by somebody else' : null].filter(Boolean);
    const kindToSend = KINDS.find((k) => k.id === m.transport);
    return h('div', { class: `message${sent ? ' sent' : ''}` },
      h('div', {}, h('span', { class: 'badge' }, kind.short), h('strong', {}, line),
        h('span', { class: 'muted' }, ` ${m.time ? `${when(m.time)} ` : ''}${notes.join(', ')}`)),
      h('div', { class: 'text' }, m.text),
      kindToSend ? h('div', { class: 'row' },
        peer ? h('button', { onclick: () => compose(kindToSend, peer, '') }, sent ? 'Write again' : 'Answer') : null,
        h('button', { onclick: () => compose(kindToSend, sent ? peer : '', m.text) }, 'Forward')) : null);
  }

  async function clearInbox() {
    if (!app.link || !await ask('Delete all messages?',
      'The inbox and the sent messages on the radio, of every kind.', 'Delete all', true)) return;
    await app.run(async () => {
      for (const e of await app.link.fsListOrEmpty(INBOX_DIR)) await app.link.fsRemove(`${INBOX_DIR}/${e.name}`);
    });
    sectors.clear();
    loadInbox(true);
  }

  // -- Compose ---------------------------------------------------------------------
  const kindIn = h('select', { id: 'msg-kind', onchange: () => { paintTo(); paintCompose(); } },
    KINDS.map((k) => h('option', { value: k.id }, k.name)));
  const toIn = h('input', { id: 'msg-to', list: 'msg-contacts', autocomplete: 'off', spellcheck: 'false', oninput: paintCompose });
  const toList = h('datalist', { id: 'msg-contacts' });
  const toRow = h('div', { class: 'row' }, h('label', { for: 'msg-to' }, 'To'), toIn, toList);
  const textIn = h('textarea', { id: 'msg-text', rows: 3, oninput: paintCompose });
  const quickIn = h('select', { 'aria-label': 'Quick text', onchange: () => {
    if (quickIn.value) textIn.value = quickIn.value;
    quickIn.value = '';
    paintCompose();
    textIn.focus();
  } });
  const note = h('p', { class: 'muted' });
  const count = h('span', { class: 'count', 'aria-live': 'polite' });
  const send = h('button', { class: 'tx', onclick: transmit }, 'Send...');
  const composer = h('div', { class: 'card' },
    h('div', { class: 'row' }, h('label', { for: 'msg-kind' }, 'Kind'), kindIn),
    toRow, note,
    h('label', { for: 'msg-text', class: 'sr' }, 'Text'), textIn,
    h('div', { class: 'row' }, quickIn, count),
    h('div', { class: 'row' }, send),
    h('p', { class: 'muted' }, 'The radio keeps only what is sent from its own menu. What goes out from here is listed under Inbox and sent until this page is closed, without its confirmation.'));

  const kind = () => KINDS.find((k) => k.id === Number(kindIn.value));

  function paintTo() {
    const k = kind();
    toRow.hidden = k.to === 'none';
    toIn.placeholder = ADDRESS_HINT[k.to];
    toList.replaceChildren(...contacts.filter((c) => c.kind.to === k.to)
      .map((c) => h('option', { value: c.address }, c.name)),
    k.to === 'station' || k.to === 'rtty' ? h('option', { value: String(BROADCAST) }, 'everybody') : '',
    k.to === 'm17' ? h('option', { value: 'ALL' }, 'everybody') : '');
    note.textContent = {
      dmr: 'The radio must be on a DMR channel; the message uses its colour code and timeslot.',
      cw: 'Sent as tones in FM, or as the settings say.',
    }[k.mode] || `The radio changes to ${k.mode.toUpperCase()} for it, then back.`;
    if (k.id === 15) note.textContent = 'A selective call of 5 digits, with the standard of the setting fm.selcall_std.';
  }

  function paintCompose() {
    const k = kind(), text = plainText(textIn.value, k), problem = messageProblem(k, toIn.value, textIn.value);
    count.textContent = `${text.length} of ${k.max}` + (textIn.value && problem ? `. ${problem}` : '') +
      (textIn.value && text !== textIn.value ? `. Goes out as: ${text}` : '');
    count.classList.toggle('warn', !!(textIn.value && problem));
    send.disabled = !!problem || !app.link;
  }

  function compose(k, to, text) {
    kindIn.value = String(k.id);
    toIn.value = to;
    textIn.value = text;
    paintTo();
    paintCompose();
    tabs.select('compose');
    (to ? textIn : toIn).focus();
  }

  async function transmit() {
    const k = kind(), to = toIn.value.trim();
    const payload = await app.run(async () => buildMessage(k, to, textIn.value));
    if (!payload) return;
    const name = contactName(contacts, k.id, to);
    const rows = [['Message', plainText(textIn.value, k)]];
    if (k.to !== 'none') rows.push(['To', name ? `${name} (${to})` : to]);
    if (!await app.confirmTx(`Send ${k.name}?`, rows,
      k.mode === 'dmr' ? MODE_NAMES[app.status?.mode] : k.mode.toUpperCase())) return;
    const ok = await app.run(async () => { await app.link.sendMessage(payload); return true; });
    if (!ok) return;
    app.toast('The radio sends it.');
    sentHere.unshift({ sequence: 0, source: 0, destination: 0, transport: k.id, text: plainText(textIn.value, k),
      sourceCall: '', destinationCall: to.toUpperCase(), flags: FLAG.SENT, time: new Date(), delivery: 'handed to the radio from this page' });
    textIn.value = '';
    paintCompose();
    paintInbox();
  }

  // -- Contacts and quick texts -----------------------------------------------------------
  const modes = KINDS.filter((k) => k.csv).map((k) => [k.csv, k.name]);
  const contactTable = fileTable(app, {
    path: MSG_CONTACTS, name: 'message-contacts', max: 64,
    note: 'Who the messenger writes to, also on the radio. With a key the texts are encrypted, at most 32 characters; the other radio needs the same key. The keys are in this file as they are.',
    columns: [
      { key: 'name', label: 'Name', check: checks.text(16, true) },
      { key: 'mode', label: 'Kind', choices: modes, check: (v) => (modes.some(([m]) => m === v) ? null : 'choose a kind') },
      { key: 'address', label: 'Address', hint: 'Callsign, DMR ID or RIC', check: (v, r) => {
        const k = KINDS.find((x) => x.csv === r.mode);
        return k ? messageProblem(k, v, 'x') : null;
      } },
      { key: 'key', label: 'Key', optional: true },
    ],
    newRow: () => ({ mode: 'dmr' }),
    actions: (r) => {
      const k = KINDS.find((x) => x.csv === r.mode);
      return k ? [{ label: 'Write', title: 'Write a message', run: () => compose(k, r.address, '') }] : [];
    },
    onLoad: () => { contacts = parseContacts(contactTable.table.text()); paintTo(); paintInbox(); },
  });
  const quickTable = fileTable(app, {
    path: MSG_QUICK, name: 'quick-texts', max: 16,
    note: 'Texts ready to send, on the radio and here.',
    columns: [{ key: 'text', label: 'Text', wide: true, check: (v) => checks.text(67, true)(v) || (v.startsWith('#') ? 'may not start with #' : null) }],
    decode: (data) => ['text', ...parseQuick(textOf(data)).map((t) => `"${t.replace(/"/g, '""')}"`)].join('\n'),
    encode: (rows) => bytesOf(rows.map((r) => r.text.trim()).join('\n') + '\n'),
    onLoad: (rows) => { quick = rows.map((r) => r.text); paintQuick(); },
  });
  function paintQuick() {
    quickIn.replaceChildren(h('option', { value: '' }, 'Quick text...'), ...quick.map((t) => h('option', { value: t }, t)));
    quickIn.hidden = !quick.length;
  }

  /** From another page: the inbox, one kind only. */
  app.showMessages = (kindId) => {
    kindFilter.value = String(kindId);
    app.select('messages');
    tabs.select('inbox');
    paintInbox();
  };

  const composePart = h('div', {}, composer);
  const tabs = parts([
    { id: 'inbox', title: 'Inbox and sent', el: inbox },
    { id: 'compose', title: 'Write', el: composePart },
    { id: 'contacts', title: 'Contacts', el: contactTable.el },
    { id: 'quick', title: 'Quick texts', el: quickTable.el },
  ]);
  root.append(h('h2', {}, 'Messages'), tabs.bar, inbox, composePart, contactTable.el, quickTable.el);
  paintTo(); paintCompose(); paintQuick(); paintInbox();

  app.on('connect', (link) => {
    app.wantEvents('messages', EVENTS.MESSAGES);
    link.on(EVT.MESSAGE, (p) => {
      const [transport, src] = unpack('BII', p);
      const from = contactName(contacts, transport, String(src)) || (src ? String(src) : '');
      app.toast(`${kindOf(transport).short}${from ? ` from ${from}` : ''}: ${textOf(p.subarray(9))}`);
      if (loaded) setTimeout(() => loadInbox(false), 1500);
    });
    paintCompose();
  });
  app.on('disconnect', () => { sectors.clear(); loaded = false; paintInbox(); paintCompose(); });
  return {
    async show() {
      if (loaded || !app.link) return;
      loaded = true;
      await contactTable.load();
      await quickTable.load();
      await loadInbox(true);
    },
  };
}
