// SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The lists of the radio as tables. Channels, contacts and zones go through
// its CSV export and import (docs/specs/config-files.md), the others are
// files of their own.

import { bytesOf, textOf, pack, toCsv } from '../hostlink.js';
import { csvTable, fileTable, checks } from '../table.js';
import { h, ask, mhz, parts } from '../ui.js';

export const id = 'codeplug';
export const title = 'Codeplug';

const MODES = ['fm', 'dmr', 'm17', 'ysf', 'rtty', 'pocsag', 'ook', 'aprs', 'cw', 'sstv',
  'dmr2', 'sonde', 'nxdn', 'dstar', 'p25'];
const CTCSS = [67.0, 69.3, 71.9, 74.4, 77.0, 79.7, 82.5, 85.4, 88.5, 91.5, 94.8, 97.4, 100.0,
  103.5, 107.2, 110.9, 114.8, 118.8, 123.0, 127.3, 131.8, 136.5, 141.3, 146.2, 151.4, 156.7,
  162.2, 167.9, 173.8, 179.9, 186.2, 192.8, 203.5, 210.7, 218.1, 225.7, 233.6, 241.8, 250.3];
const LIST_MAX = 32;   // Members of a scan list and of a group list
const YES = [['0', 'no'], ['1', 'yes']];

const isNumber = (v) => /^\d+$/.test(v);
const frequency = (needed) => (v) => (v === '' && !needed ? null
  : (isNumber(v) && Number(v) >= 1e6 && Number(v) < 2 ** 32 ? null : 'Hz, as 145500000'));
const tone = (v) => (v === '' || /^off$/i.test(v) || /^D[0-7]{3}[NI]$/i.test(v) ||
  CTCSS.some((t) => t === Number(v)) ? null : 'off, a CTCSS tone as 88.5, or a DCS code as D023N');
const choice = (list) => (v) => (v === '' || list.includes(v.toLowerCase()) ? null : list.join(', '));
const numbers = (max, count) => (v) => {
  const n = v.trim().split(/\s+/).filter(Boolean);
  if (n.some((x) => !isNumber(x) || Number(x) < 1 || Number(x) > max)) return `numbers from 1 to ${max}, with spaces`;
  return n.length > count ? `at most ${count}` : null;
};
const latitude = { key: 'latitude', label: 'Latitude', check: checks.number(-90, 90, false) };
const longitude = { key: 'longitude', label: 'Longitude', check: checks.number(-180, 180, false) };

/** Records of LIST_MAX little-endian numbers, 0 ending a shorter list, as CSV. */
export function decodeLists(data, size) {
  const rows = [['list', 'members']];
  for (let at = 0; at + size * LIST_MAX <= data.length; at += size * LIST_MAX) {
    const members = [];
    for (let i = 0; i < LIST_MAX; i++) {
      let v = 0;
      for (let b = size - 1; b >= 0; b--) v = v * 256 + data[at + i * size + b];
      if (!v) break;
      members.push(v);
    }
    rows.push([String(rows.length), members.join(' ')]);
  }
  return toCsv(rows);
}

export function encodeLists(rows, size) {
  const count = Math.max(0, ...rows.map((r) => Number(r.list)));
  const out = new Uint8Array(count * size * LIST_MAX);
  for (const r of rows) {
    r.members.trim().split(/\s+/).filter(Boolean).forEach((v, i) =>
      out.set(pack(size === 2 ? 'H' : 'I', Number(v)), ((Number(r.list) - 1) * LIST_MAX + i) * size));
  }
  return out;
}

export function init(root, app) {
  // -- Channels, contacts and zones ----------------------------------------------------
  const info = h('span', { class: 'muted' });
  const write = h('button', { class: 'primary', disabled: true, onclick: save }, 'Write to radio');
  let read = false;
  const next = (rows) => String(Math.max(0, ...rows.map((r) => Number(r.number) || 0)) + 1);
  const number = { key: 'number', label: 'No.', check: checks.whole(1, 65535, false) };
  const numbered = (list, base) => () => [['', ''], ...cps[list].table.rows
    .map((r) => [String(Number(r.number) - base), `${Number(r.number) - base}: ${r.name}`])];
  const onChange = () => { write.disabled = !app.link; };

  const cps = {
    channels: { mask: 2, path: '/config/channels.csv', table: csvTable({
      name: 'channels', onChange,
      columns: [number,
        { key: 'name', label: 'Name', check: checks.text(31, true), wide: true },
        { key: 'mode', label: 'Mode', choices: MODES, check: choice(MODES) },
        { key: 'rx_hz', label: 'RX, Hz', check: frequency(true) },
        { key: 'tx_hz', label: 'TX, Hz', check: frequency(false) },
        { key: 'bandwidth_khz', label: 'kHz', choices: ['12.5', '25'] },
        { key: 'power_mw', label: 'Power, mW', check: checks.whole(0, 100000) },
        { key: 'rx_only', label: 'RX only', choices: YES },
        { key: 'rx_tone', label: 'RX tone', check: tone },
        { key: 'tx_tone', label: 'TX tone', check: tone },
        { key: 'rx_cc', label: 'RX CC', check: checks.whole(0, 15) },
        { key: 'tx_cc', label: 'TX CC', check: checks.whole(0, 15) },
        { key: 'timeslot', label: 'Slot', choices: ['', '1', '2'] },
        { key: 'rx_can', label: 'RX CAN', check: checks.whole(0, 15) },
        { key: 'tx_can', label: 'TX CAN', check: checks.whole(0, 15) },
        { key: 'rx_ran', label: 'RX RAN', check: checks.whole(0, 63) },
        { key: 'tx_ran', label: 'TX RAN', check: checks.whole(0, 63) },
        { key: 'contact', label: 'Contact', choices: numbered('contacts', 1), check: checks.whole(0, 65535) },
        { key: 'scan_list', label: 'Scan list', check: checks.whole(0, 255) },
        { key: 'group_list', label: 'Group list', check: checks.whole(0, 255) },
        { key: 'descr', label: 'Description', check: checks.text(31), wide: true }],
      newRow: (rows) => ({ number: next(rows), mode: 'fm', bandwidth_khz: '12.5', power_mw: '1000', rx_only: '0', rx_tone: 'off', tx_tone: 'off' }),
      actions: (r) => [{ label: 'Tune', title: 'Go to this channel on the radio, as it is stored there',
        run: () => app.run(async () => { await app.link.channel(Number(r.number)); app.toast(`Channel ${r.number}`); }) }],
    }) },
    contacts: { mask: 1, path: '/config/contacts.csv', table: csvTable({
      name: 'contacts', onChange,
      columns: [number,
        { key: 'name', label: 'Name', check: checks.text(31, true), wide: true },
        { key: 'mode', label: 'Mode', choices: ['dmr', 'm17'] },
        { key: 'dmr_id', label: 'DMR ID or talk group', check: checks.whole(0, 16777215) },
        { key: 'call_type', label: 'Call', choices: [['', ''], ['group', 'talk group'], ['private', 'private'], ['all', 'all']] },
        { key: 'rx_tone', label: 'Beep', choices: [['', ''], ...YES] },
        { key: 'm17_address', label: 'M17 address', hint: '12 hex digits', check: (v) => (v === '' || /^[0-9a-f]{12}$/i.test(v) ? null : '12 hex digits') }],
      newRow: (rows) => ({ number: next(rows), mode: 'dmr', call_type: 'group', rx_tone: '0' }),
    }) },
    zones: { mask: 4, path: '/config/zones.csv', table: csvTable({
      name: 'zones', onChange,
      columns: [number,
        { key: 'name', label: 'Name', check: checks.text(31, true) },
        { key: 'channels', label: 'Channels', hint: 'Channel numbers with spaces: 1 2 5', check: numbers(65535, 1024), wide: true }],
      newRow: (rows) => ({ number: next(rows) }),
    }) },
  };

  async function load(asked = true) {
    if (!app.link) return;
    if (asked && Object.values(cps).some((c) => c.table.dirty) &&
        !await ask('Discard the changes?', 'The tables were changed here and not written.', 'Discard')) return;
    info.textContent = 'Reading...';
    const ok = await app.run(async () => {
      await app.link.configExport();
      for (const c of Object.values(cps)) {
        const data = await app.link.fsReadOrNull(c.path);
        c.table.set(data ? textOf(data) : '');
      }
      // The names of the contacts are choices of the channels
      cps.channels.table.render();
      return true;
    });
    read = !!ok;
    info.textContent = '';
    write.disabled = true;
  }

  async function save() {
    const changed = Object.entries(cps).filter(([, c]) => c.table.dirty);
    if (!changed.length) { app.toast('Nothing changed'); return; }
    for (const [name, c] of changed) {
      const [bad] = c.table.problems();
      if (bad) { tabs.select(name); app.toast(`${name}, ${bad}`, true); return; }
    }
    if (!await ask('Write to the radio?', [
      `Changed: ${changed.map(([name]) => name).join(', ')}.`,
      'With the setting csv_merge off, as delivered, a channel or contact without a row here is deleted on the radio.',
    ], 'Write')) return;
    info.textContent = 'Writing...';
    await app.run(async () => {
      let mask = 0;
      for (const [, c] of changed) {
        await app.link.fsStore(c.path, bytesOf(c.table.text()));
        mask |= c.mask;
      }
      const r = await app.link.configImport(mask);
      app.toast(`${r.applied} rows taken` + (r.skipped ? `, ${r.skipped} refused (first: line ${r.first}${await refusal()})` : ''), r.skipped > 0);
      await load(false);
    });
    info.textContent = '';
  }

  /** The radio's reason for the last refused field, from its log file. */
  async function refusal() {
    try {
      const lines = textOf(await app.link.fsRead('/log/current.txt')).split('\n');
      const last = lines.reverse().find((l) => l.includes(' refused'));
      return last ? `: ${last.replace(/^.*config: /, '')}` : ', see the log';
    } catch (e) {
      return ', see the log';
    }
  }

  // -- Files of their own ------------------------------------------------------------------
  const listColumns = (label, max) => [
    { key: 'list', label: 'List', check: checks.whole(1, 255, false) },
    { key: 'members', label, hint: 'Numbers with spaces', check: numbers(max, LIST_MAX), wide: true }];
  const lists = (path, name, size, label, max, note) => fileTable(app, { path, name, note,
    columns: listColumns(label, max),
    decode: (data) => decodeLists(data, size), encode: (rows) => encodeLists(rows, size),
    newRow: (rows) => ({ list: String(Math.max(0, ...rows.map((r) => Number(r.list) || 0)) + 1) }) });
  const go = (r) => ({ label: 'Tune', title: 'Tune the radio to it', run: () => app.run(async () => {
    await app.link.setFreq(Number(r.rx_hz || r.freq_hz), Number(r.tx_hz || 0));
    app.toast(`${mhz(Number(r.rx_hz || r.freq_hz))} MHz`);
  }) });

  const files = {
    scanlists: ['Scan lists', lists('/cps/scanlists.bin', 'scan-lists', 2, 'Channels', 65535,
      'A channel scans the list with its number in the column Scan list.')],
    groups: ['Group lists', lists('/cps/rxgroups.bin', 'group-lists', 4, 'Talk groups', 16777215,
      'The talk groups a DMR channel opens for, by its column Group list.')],
    m17: ['M17', fileTable(app, { path: '/m17/dest.txt', name: 'm17-destinations',
      note: 'Reflectors with their module, and stations: offered when a destination is chosen on the radio. At most 32 of each.',
      columns: [
        { key: 'kind', label: 'Kind', choices: [['R', 'reflector'], ['S', 'station']], check: choice(['r', 's']) },
        { key: 'name', label: 'Name', check: (v, r) => (/^[A-Z0-9/.-]+$/i.test(v) && v.length <= (r.kind === 'R' ? 8 : 9) ? null
          : 'letters and digits, 8 of a reflector, 9 of a station') },
        { key: 'module', label: 'Module', check: (v, r) => (r.kind === 'S' || /^[A-Z]$/i.test(v) ? null : 'a letter') }],
      decode: (data) => toCsv([['kind', 'name', 'module'], ...textOf(data).split(/\r?\n/)
        .map((l) => l.trim().split(/\s+/)).filter((f) => f[0] === 'R' || f[0] === 'S')
        .map(([k, n = '', m = '']) => [k, n, m])]),
      encode: (rows) => bytesOf(rows.map((r) => (r.kind === 'R' ? `R ${r.name} ${r.module}` : `S ${r.name}`).toUpperCase()).join('\n') + '\n'),
      newRow: () => ({ kind: 'R', module: 'A' }) })],
    rics: ['Pager RICs', fileTable(app, { path: '/pocsag/rics.csv', name: 'rics', max: 32,
      note: 'The names of the RICs whose pages the radio shows.',
      columns: [{ key: 'ric', label: 'RIC', check: checks.whole(0, 2097151, false) },
        { key: 'name', label: 'Name', check: checks.text(11, true) }] })],
    waypoints: ['Waypoints', fileTable(app, { path: '/gps/waypoints.csv', name: 'waypoints', max: 64,
      note: 'Places the radio points to. Drawn in Heard > Map.',
      columns: [{ key: 'name', label: 'Name', check: checks.text(16, true) }, latitude, longitude] })],
    repeaters: ['Repeaters', fileTable(app, { path: '/gps/repeaters.csv', name: 'repeaters',
      note: 'The radio shows the nearest 16 of them. Any column of the channels may be added in a CSV.',
      columns: [{ key: 'name', label: 'Name', check: checks.text(31, true) }, latitude, longitude,
        { key: 'rx_hz', label: 'RX, Hz', check: frequency(true) }, { key: 'tx_hz', label: 'TX, Hz', check: frequency(false) },
        { key: 'tx_tone', label: 'TX tone', check: tone }],
      actions: (r) => [go(r)] })],
    remotes: ['Remotes', fileTable(app, { path: '/ook/presets.csv', name: 'remotes', max: 64,
      note: 'Codes of 433 MHz remotes and sockets, sent from the radio\'s OOK menu.',
      columns: [{ key: 'name', label: 'Name', check: checks.text(31, true) },
        { key: 'protocol', label: 'Protocol', choices: ['PT2262', 'EV1527', 'rc-switch', 'Intertechno', 'Manchester'] },
        { key: 'code', label: 'Code', hint: 'Decimal, 0x hex, or the trits 0, 1, F of a PT2262',
          check: (v) => (/^(0x[0-9a-f]+|[01F2]+|\d+)$/i.test(v) ? null : 'decimal, 0x hex or trits') },
        { key: 'argument', label: 'Argument', check: checks.whole(0, 4294967295) },
        { key: 'extra', label: 'Extra', check: checks.whole(0, 4294967295) },
        { key: 'pulse_us', label: 'Pulse, us', check: checks.whole(1, 65535, false) },
        { key: 'repeats', label: 'Repeats', check: checks.whole(1, 255, false) },
        { key: 'freq_hz', label: 'Hz', hint: 'Empty: the channel\'s', check: frequency(false) }],
      newRow: () => ({ protocol: 'EV1527', pulse_us: '350', repeats: '8', freq_hz: '433920000' }) })],
  };

  const buttons = h('div', { class: 'row' }, h('button', { onclick: () => load() }, 'Read from radio'), write, info);
  const names = { channels: 'Channels', contacts: 'Contacts and talk groups', zones: 'Zones' };
  const all = [...Object.keys(cps).map((k) => ({ id: k, title: names[k], el: cps[k].table.box })),
    ...Object.entries(files).map(([k, [name, f]]) => ({ id: k, title: name, el: f.el }))];
  const tabs = parts(all, (which) => {
    buttons.hidden = !(which in cps);
    if (which in cps) { if (!read) load(false); } else files[which][1].show();
  });
  root.append(h('h2', {}, 'Codeplug'), tabs.bar, buttons, ...all.map((p) => p.el));

  app.on('disconnect', () => { read = false; write.disabled = true; });
  return {
    show() {
      const which = tabs.current;
      if (which in cps) { if (!read && !Object.values(cps).some((c) => c.table.dirty)) load(false); } else files[which][1].show();
    },
  };
}
