// SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Text messages: what each kind carries, the payload of the host link, the
// inbox files, the messenger's contacts and quick texts.

import { bytesOf, textOf, concat, pack, unpack, crc16, parseCsv } from './hostlink.js';

export const BROADCAST = 0xFFFFFF;

/**
 * Kinds of message, enum sms_transport of protocols/data/sms_history.h.
 * to: what the address is; max: characters of a text; csv: the name in
 * /msg/contacts.csv; mode: the channel it needs or changes to.
 */
export const KINDS = [
  { id: 4, name: 'DMR (Motorola TMS)', short: 'DMR', to: 'dmr', max: 64, csv: 'dmr', mode: 'dmr' },
  { id: 9, name: 'DMR standard', short: 'DMR std', to: 'dmr', max: 64, csv: 'dmr-standard', mode: 'dmr' },
  { id: 10, name: 'DMR ETSI', short: 'DMR ETSI', to: 'dmr', max: 64, csv: 'dmr-etsi', mode: 'dmr' },
  { id: 11, name: 'DMR Hytera', short: 'DMR Hyt', to: 'dmr', max: 64, csv: 'dmr-hytera', mode: 'dmr' },
  { id: 12, name: 'DMR defined data', short: 'DMR def', to: 'dmr', max: 64, csv: 'dmr-defined', mode: 'dmr' },
  { id: 8, name: 'M17', short: 'M17', to: 'm17', max: 64, csv: 'm17', mode: 'm17' },
  { id: 13, name: 'Mesh (over M17)', short: 'Mesh', to: 'station', max: 32, csv: 'mesh', mode: 'm17' },
  { id: 3, name: 'APRS', short: 'APRS', to: 'aprs', max: 67, csv: 'aprs', mode: 'aprs' },
  { id: 2, name: 'POCSAG page', short: 'POCSAG', to: 'ric', max: 40, csv: 'pocsag', mode: 'pocsag' },
  { id: 1, name: 'RTTY', short: 'RTTY', to: 'rtty', max: 20, csv: 'rtty', mode: 'rtty' },
  { id: 5, name: 'CW (Morse)', short: 'CW', to: 'none', max: 52, mode: 'cw' },
  { id: 6, name: 'Hellschreiber', short: 'Hell', to: 'none', max: 52, mode: 'cw' },
  { id: 7, name: 'DTMF digits', short: 'DTMF', to: 'none', max: 52, mode: 'cw' },
  { id: 15, name: '5-tone call', short: '5-tone', to: 'none', max: 5, mode: 'cw' },
];
/** Received only. */
export const WEATHER = { id: 14, name: 'Weather warning', short: 'Warning' };
export const FLEX = { id: 18, name: 'FLEX page', short: 'FLEX' };
export const RECEIVED = [WEATHER, FLEX,
  { id: 16, name: 'Call of a ship', short: 'Ship' },
  { id: 17, name: 'Distress beacon', short: 'Beacon' }];

export const kindOf = (id) => [...KINDS, ...RECEIVED].find((k) => k.id === id) ||
  { id, name: `kind ${id}`, short: `kind ${id}` };

const NUMBERS = {
  dmr: { name: 'DMR ID', min: 1, max: 0xFFFFFF },
  station: { name: 'station ID', min: 1, max: BROADCAST },
  rtty: { name: 'station ID', min: 0, max: 0xFFFFFF },
  ric: { name: 'RIC', min: 0, max: 0x1FFFFF },
};

export const ADDRESS_HINT = {
  dmr: 'DMR ID', m17: 'callsign, ALL for everybody',
  station: 'DMR ID or callsign of the station, 16777215 for everybody', aprs: 'callsign, as N0CALL-7',
  ric: 'RIC, 0 to 2097151', rtty: 'station ID, 16777215 for everybody', none: '',
};

/** The text as the modes can carry it: accents dropped, one line. */
export function plainText(text, kind) {
  const t = text.normalize('NFKD').replace(/[\u0300-\u036f]/g, '')
    .replace(/[\u2018\u2019]/g, "'").replace(/[\u201c\u201d]/g, '"')
    .replace(/[\u2013\u2014]/g, '-').replace(/\s*[\r\n]+\s*/g, ' ')
    .replace(/[^\x20-\x7e]/g, '?');
  return kind.id === 1 || kind.id === 7 ? t.toUpperCase() : t;
}

/** Why a message cannot be sent, null when it can. */
export function messageProblem(kind, address, text) {
  const addr = address.trim();
  const number = NUMBERS[kind.to];
  if (kind.to === 'station' && !/^\d+$/.test(addr)) {
    if (!/^[A-Za-z0-9/]{1,9}$/.test(addr)) return 'The recipient is a DMR ID or a callsign';
  } else if (number) {
    if (!/^\d+$/.test(addr)) return `The recipient is a number: ${number.name}`;
    const v = Number(addr);
    if (v < number.min || v > number.max) return `${number.name}: ${number.min} to ${number.max}`;
  }
  if (kind.to === 'm17' && !/^[A-Za-z0-9/.-]{1,9}$/.test(addr)) {
    return 'The recipient is a callsign of up to 9 characters, ALL for everybody';
  }
  if (kind.to === 'aprs' && !/^[A-Za-z0-9-]{1,9}$/.test(addr)) {
    return 'The recipient is a callsign of up to 9 characters, as N0CALL-7';
  }
  const t = plainText(text, kind);
  if (!t.trim()) return 'The message is empty';
  if (kind.id === 15) return /^\d{5}$/.test(t) ? null : 'A 5-tone ID has 5 digits';
  if (t.length > kind.max) return `${t.length} characters, ${kind.name} carries ${kind.max}`;
  if (kind.id === 7 && !/^[0-9*#A-D]+$/.test(t)) return 'DTMF digits are 0-9, *, # and A-D';
  return null;
}

/** Payload of HOSTLINK_CMD_SEND_SMS. */
export function buildMessage(kind, address, text) {
  const problem = messageProblem(kind, address, text);
  if (problem) throw new Error(problem);
  const addr = address.trim();
  const body = bytesOf(plainText(text, kind));
  if (NUMBERS[kind.to] && /^\d+$/.test(addr)) return concat(pack('BI', kind.id, Number(addr)), body);
  if (kind.to === 'none') return concat(pack('BI', kind.id, 0), body);
  return concat(pack('BI', kind.id, 0), bytesOf(addr.toUpperCase()), Uint8Array.of(0), body);
}

// -- The inbox: sectors of protocols/data/sms_history.c -------------------------------

export const INBOX_DIR = '/sms/inbox';
const MAGIC = 0x48534D52;
const RECORD = 112;
const PER_SECTOR = 36;
const EPOCH = Date.UTC(2020, 0, 1);
export const FLAG = { SENT: 1, ENCRYPTED: 2, UNREADABLE: 4, REPLAYED: 8 };

const cstr = (bytes) => { const end = bytes.indexOf(0); return textOf(end < 0 ? bytes : bytes.subarray(0, end)); };

/** The messages of a file of the inbox; damaged ones are left out. */
export function parseInbox(data) {
  const out = [];
  for (let slot = 0; slot < PER_SECTOR && (slot + 1) * RECORD <= data.length; slot++) {
    const r = data.slice(slot * RECORD, (slot + 1) * RECORD);
    const [magic, sequence, source, destination, crc] = unpack('IIIIH', r);
    if (magic !== MAGIC || r[19] >= 68) continue;
    r[16] = r[17] = 0;
    if (crc16(r) !== crc) continue;
    const minutes = r[109] | (r[110] << 8) | (r[111] << 16);
    const mark = data[PER_SECTOR * RECORD + slot];
    out.push({ sequence, source, destination, transport: r[18],
      text: textOf(r.subarray(20, 20 + r[19])), sourceCall: cstr(r.subarray(88, 98)),
      destinationCall: cstr(r.subarray(98, 108)), flags: r[108],
      time: minutes ? new Date(EPOCH + minutes * 60000) : null,
      delivery: mark === 0 ? 'confirmed' : mark === 0xF0 ? 'no answer' : 'sent' });
  }
  return out;
}

/** The other end of a message, as an address to answer to. */
export function peerOf(m) {
  if (m.flags & FLAG.SENT) return m.destinationCall || String(m.destination);
  if (m.transport === 2 || m.transport === FLEX.id) return String(m.destination);     // A page: its RIC
  return m.sourceCall || (m.source ? String(m.source) : '');
}

// -- Contacts of the messenger ------------------------------------------------------------

export const MSG_CONTACTS = '/msg/contacts.csv';
export const MSG_QUICK = '/msg/quick.txt';

/** {name, kind, address, key} of the lines that are contacts. */
export function parseContacts(text) {
  return parseCsv(text).filter((r) => r.length >= 3 && r[0] !== 'name' && !r[0].startsWith('#'))
    .map(([name, mode, address, key = '']) => ({ name, address, key,
      kind: KINDS.find((k) => k.csv === mode.trim().toLowerCase()) }))
    .filter((c) => c.kind);
}

export function parseQuick(text) {
  return text.split(/\r?\n/).map((l) => l.trim()).filter((l) => l && !l.startsWith('#'));
}

const sameNetwork = (a, b) => a === b || (kindOf(a).to === 'dmr' && kindOf(b).to === 'dmr');

export function contactName(contacts, transport, address) {
  const c = contacts.find((x) => sameNetwork(x.kind.id, transport) &&
    x.address.toUpperCase() === address.toUpperCase());
  return c ? c.name : '';
}
