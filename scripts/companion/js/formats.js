// SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Files made or read by the page: pictures, archives, the DMR user database.

import { bytesOf, textOf, concat, pack, unpack, crc16, rgb565, parseCsv } from './hostlink.js';

// -- Pictures -------------------------------------------------------------------------

/** A 24 bit bitmap, bottom row first, of RGBA pixels. */
export function bmpBytes(rgba, width, height) {
  const stride = (width * 3 + 3) & ~3;
  const out = new Uint8Array(54 + stride * height);
  out.set(concat(bytesOf('BM'), pack('IIIIiiHHIIiiII', out.length, 0, 54, 40, width, height,
    1, 24, 0, stride * height, 2835, 2835, 0, 0)));
  for (let y = 0; y < height; y++) {
    let o = 54 + (height - 1 - y) * stride;
    for (let x = 0; x < width; x++) {
      const i = (y * width + x) * 4;
      out[o++] = rgba[i + 2]; out[o++] = rgba[i + 1]; out[o++] = rgba[i];
    }
  }
  return out;
}

/** RGBA pixels {width, height, data} of a bitmap with 16 (RGB565) or 24 bits. */
export function parseBmp(b) {
  if (b.length < 54 || b[0] !== 0x42 || b[1] !== 0x4D) throw new Error('not a bitmap');
  const [offset] = unpack('I', b, 10);
  const [width, h, , bits] = unpack('iiHH', b, 18);
  const height = Math.abs(h);
  if (width < 1 || height < 1 || width > 4096 || height > 4096 || (bits !== 16 && bits !== 24)) {
    throw new Error('not a bitmap of the radio');
  }
  const stride = ((width * bits / 8) + 3) & ~3;
  const data = new Uint8ClampedArray(width * height * 4);
  for (let y = 0; y < height; y++) {
    const row = offset + (h < 0 ? y : height - 1 - y) * stride;
    for (let x = 0; x < width; x++) {
      const o = (y * width + x) * 4;
      const i = row + x * bits / 8;
      // Rows missing at the end of a file cut short stay black
      if (i + bits / 8 <= b.length) {
        if (bits === 16) data.set(rgb565(b[i] | (b[i + 1] << 8)), o);
        else { data[o] = b[i + 2]; data[o + 1] = b[i + 1]; data[o + 2] = b[i]; }
      }
      data[o + 3] = 255;
    }
  }
  return { width, height, data };
}

/** Number, time and mode of the name of a saved SSTV picture. */
export function sstvName(name) {
  const m = /^(\d{5})_(?:(\d{4})(\d\d)(\d\d)-(\d\d)(\d\d)_)?([^.]*)\.bmp$/.exec(name);
  if (!m) return null;
  return { number: Number(m[1]), mode: m[7],
    time: m[2] ? `${m[2]}-${m[3]}-${m[4]} ${m[5]}:${m[6]}` : '' };
}

// -- tar archives: the ustar format of POSIX.1-2017, pax, "ustar Interchange Format"

const BLOCK = 512;

function tarHeader(name, size, mtime) {
  const h = new Uint8Array(BLOCK);
  let base = bytesOf(name), prefix = new Uint8Array(0);
  if (base.length > 100) {
    const cut = name.lastIndexOf('/');
    prefix = bytesOf(name.slice(0, cut));
    base = bytesOf(name.slice(cut + 1));
    if (cut < 1 || prefix.length > 155 || base.length > 100) throw new Error(`${name}: name too long`);
  }
  const octal = (v, digits) => bytesOf(v.toString(8).padStart(digits, '0'));
  h.set(base);
  h.set(octal(0o644, 7), 100); h.set(octal(0, 7), 108); h.set(octal(0, 7), 116);
  h.set(octal(size, 11), 124); h.set(octal(Math.floor(mtime / 1000), 11), 136);
  h.fill(0x20, 148, 156);
  h[156] = 0x30;
  h.set(bytesOf('ustar\x0000'), 257);
  h.set(prefix, 345);
  h.set(octal(h.reduce((n, v) => n + v, 0), 6), 148);
  h[154] = 0;
  return h;
}

/** An archive of [{name, data}], as a list of pieces for a Blob. */
export function tarPieces(files, mtime = Date.now()) {
  const out = [];
  for (const f of files) {
    out.push(tarHeader(f.name, f.data.length, mtime), f.data,
      new Uint8Array((BLOCK - (f.data.length % BLOCK)) % BLOCK));
  }
  out.push(new Uint8Array(2 * BLOCK));
  return out;
}

/** The files of an archive: [{name, data}]. */
export function parseTar(b) {
  const files = [];
  const str = (at, n) => textOf(b.subarray(at, at + n)).replace(/\0.*$/s, '');
  for (let at = 0; at + BLOCK <= b.length && b[at] !== 0;) {
    const size = parseInt(str(at + 124, 12).trim(), 8);
    if (str(at + 257, 5) !== 'ustar' || !(size >= 0) || at + BLOCK + size > b.length) {
      throw new Error('not an archive made by this page, or cut short');
    }
    const prefix = str(at + 345, 155);
    const type = b[at + 156];
    if (type === 0x30 || type === 0) {
      files.push({ name: (prefix ? prefix + '/' : '') + str(at, 100),
        data: b.subarray(at + BLOCK, at + BLOCK + size) });
    }
    at += BLOCK + Math.ceil(size / BLOCK) * BLOCK;
  }
  return files;
}

// -- The user database, core/userdb.h, as rtxctl.py userdb-import makes it ------------

export const USERDB_PATH = '/db/users.bin';
const CALL_SIZE = 8, NAME_SIZE = 13, ID_MAX = 0xFFFFFF;
const COLUMNS = {
  id: ['radio_id', 'id', 'radio id', 'dmr id', 'dmrid'],
  call: ['callsign', 'call'], name: ['first_name', 'name', 'fname'],
};

/** Users [id, call, name] of a CSV with a header row, ascending by ID. */
export function parseUsers(text, prefixes = []) {
  const rows = parseCsv(text);
  const header = (rows.shift() || []).map((c) => c.replace(/^\ufeff/, '').trim().toLowerCase());
  const col = {};
  for (const [key, names] of Object.entries(COLUMNS)) {
    const name = names.find((n) => header.includes(n));
    if (!name) throw new Error(`no column ${names[0].toUpperCase()} in the first row`);
    col[key] = header.indexOf(name);
  }
  const users = new Map();
  for (const r of rows) {
    const field = (r[col.id] || '').trim();
    if (!/^\d+$/.test(field) || (prefixes.length && !prefixes.some((p) => field.startsWith(p)))) continue;
    const id = Number(field);
    if (id < 1 || id > ID_MAX || users.has(id)) continue;
    users.set(id, [id, (r[col.call] || '').trim(), (r[col.name] || '').trim()]);
  }
  return [...users.values()].sort((a, b) => a[0] - b[0]);
}

const ascii = (text, size) => bytesOf(text.normalize('NFKD').replace(/[^\x00-\x7f]/g, '')).subarray(0, size);

export function buildUserdb(users) {
  const record = 3 + CALL_SIZE + NAME_SIZE;
  const out = new Uint8Array(16 + record * users.length);
  const head = pack('IHHI', 0x4244554F, 1, record, users.length);
  out.set(head);
  out.set(pack('HH', crc16(head), 0), 12);
  users.forEach(([id, call, name], i) => {
    const o = 16 + i * record;
    out.set([id & 0xFF, (id >> 8) & 0xFF, id >> 16], o);
    out.set(ascii(call, CALL_SIZE), o + 3);
    out.set(ascii(name, NAME_SIZE), o + 3 + CALL_SIZE);
  });
  return out;
}
