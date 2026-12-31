// SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The host link of the radio (openrtx/include/core/hostlink.h), as
// scripts/rtxctl.py speaks it: SLIP framing, commands, events.

export const RESPONSE = 0x80;

export const CMD = {
  PING: 0x01, STATUS: 0x02, SET_FREQ: 0x03, SET_MODE: 0x04, SET_DMR: 0x05,
  SET_POWER: 0x06, SET_EVENTS: 0x07, MEMORY: 0x08, CRASH_REPORT: 0x0A,
  STACKS: 0x0B, SET_SQUELCH: 0x0D, KEY: 0x20, SCREEN: 0x21, PTT: 0x22,
  AUDIO: 0x23, FS_INFO: 0x50, FS_LIST: 0x51, FS_STAT: 0x52, FS_READ: 0x53,
  FS_WRITE: 0x54, FS_REMOVE: 0x55, FS_MKDIR: 0x56, FS_RENAME: 0x57,
  SET_BANDWIDTH: 0x5B, SCOPE: 0x62, LOG: 0x66, CONFIG: 0x69,
  RECORDER: 0x6A, TRACE: 0x6B,
};

export const EVT = {
  MESSAGE: 0x40, SCREEN: 0x44, AUDIO: 0x45, SCOPE: 0x47, LOG: 0x4A,
  RECORDER: 0x4D,
};

export const EVENTS = { MESSAGES: 1, SCREEN: 8, AUDIO: 16 };

export const MODES = {
  fm: 1, dmr: 2, m17: 3, rtty: 4, pocsag: 5, ook: 6, aprs: 7, cw: 8,
  sstv: 9, dmr2: 10, ysf: 11,
};
export const MODE_NAMES = Object.fromEntries(
  Object.entries(MODES).map(([k, v]) => [v, k.toUpperCase()]));
MODE_NAMES[0] = 'NONE';
MODE_NAMES[12] = 'SCOPE';

// enum key, openrtx/include/interfaces/keyboard.h
export const KEYS = {};
for (let d = 0; d < 10; d++) KEYS[String(d)] = 1 << d;
Object.assign(KEYS, {
  star: 1 << 10, hash: 1 << 11, enter: 1 << 12, esc: 1 << 13, up: 1 << 14,
  down: 1 << 15, left: 1 << 16, right: 1 << 17, moni: 1 << 18,
  f1: 1 << 19, f2: 1 << 20, f3: 1 << 21, f4: 1 << 22, f5: 1 << 23,
  f6: 1 << 24, volup: 1 << 25, voldown: 1 << 26,
});

export const STATUS_NAMES = {
  1: 'not in the right mode, or TX is disabled', 2: 'no such file or area', 5: 'error',
  9: 'file not open for that', 11: 'try again', 12: 'out of memory',
  16: 'busy', 17: 'file exists', 19: 'no file system on the radio',
  20: 'not a directory', 21: 'is a directory', 22: 'invalid argument',
  27: 'file too large', 28: 'file system full', 34: 'out of range',
  36: 'name too long', 39: 'directory not empty', 95: 'not supported',
  110: 'repeater did not answer', 125: 'canceled',
};

export const FS_READ_MAX = 512;
export const FS_WRITE_MAX = 256;
export const FS_TYPE_DIR = 2;
export const AUDIO_SAMPLES = 160;
export const PTT_KEEPALIVE_MS = 1000;

export class LinkError extends Error {
  constructor(message, status = 0) {
    super(message);
    this.status = status;
  }
}

// -- Framing --------------------------------------------------------------

/** CRC-16/XMODEM, crc_ccitt() of the firmware. */
export function crc16(data) {
  let crc = 0;
  for (const byte of data) {
    crc ^= byte << 8;
    for (let i = 0; i < 8; i++) {
      crc = (crc & 0x8000) ? ((crc << 1) ^ 0x1021) & 0xFFFF : (crc << 1) & 0xFFFF;
    }
  }
  return crc;
}

const END = 0xC0, ESC = 0xDB, ESC_END = 0xDC, ESC_ESC = 0xDD;

export function slipEncode(frame) {
  const out = [END];
  for (const b of frame) {
    if (b === END) out.push(ESC, ESC_END);
    else if (b === ESC) out.push(ESC, ESC_ESC);
    else out.push(b);
  }
  out.push(END);
  return Uint8Array.from(out);
}

export class SlipDecoder {
  constructor() { this.buf = []; this.esc = false; }

  /** Feed bytes; returns the frames completed. */
  feed(data) {
    const frames = [];
    for (const b of data) {
      if (b === END) {
        if (this.buf.length) frames.push(Uint8Array.from(this.buf));
        this.buf = []; this.esc = false;
      } else if (this.esc) {
        this.buf.push(b === ESC_END ? END : b === ESC_ESC ? ESC : b);
        this.esc = false;
      } else if (b === ESC) {
        this.esc = true;
      } else {
        this.buf.push(b);
      }
    }
    return frames;
  }
}

export function buildFrame(type, seq, payload = new Uint8Array(0)) {
  const frame = new Uint8Array(payload.length + 4);
  frame[0] = type; frame[1] = seq; frame.set(payload, 2);
  const crc = crc16(frame.subarray(0, payload.length + 2));
  frame[payload.length + 2] = crc >> 8;
  frame[payload.length + 3] = crc & 0xFF;
  return frame;
}

/** [type, seq, payload], or null for a bad frame (debug text, bad CRC). */
export function parseFrame(frame) {
  if (frame.length < 4) return null;
  const body = frame.subarray(0, frame.length - 2);
  const crc = (frame[frame.length - 2] << 8) | frame[frame.length - 1];
  if (crc16(body) !== crc) return null;
  return [body[0], body[1], body.subarray(2)];
}

// -- Packing ----------------------------------------------------------------

const SIZES = { B: 1, b: 1, H: 2, h: 2, I: 4, i: 4 };

/** Little endian struct: letters B b H h I i. Returns the values. */
export function unpack(fmt, data, offset = 0) {
  const view = new DataView(data.buffer, data.byteOffset, data.byteLength);
  const out = [];
  for (const c of fmt) {
    switch (c) {
      case 'B': out.push(view.getUint8(offset)); break;
      case 'b': out.push(view.getInt8(offset)); break;
      case 'H': out.push(view.getUint16(offset, true)); break;
      case 'h': out.push(view.getInt16(offset, true)); break;
      case 'I': out.push(view.getUint32(offset, true)); break;
      case 'i': out.push(view.getInt32(offset, true)); break;
      default: throw new Error('bad format ' + c);
    }
    offset += SIZES[c];
  }
  return out;
}

export function pack(fmt, ...values) {
  const out = new Uint8Array(fmt.split('').reduce((n, c) => n + SIZES[c], 0));
  const view = new DataView(out.buffer);
  let o = 0;
  [...fmt].forEach((c, i) => {
    const v = values[i];
    switch (c) {
      case 'B': view.setUint8(o, v); break;
      case 'b': view.setInt8(o, v); break;
      case 'H': view.setUint16(o, v, true); break;
      case 'h': view.setInt16(o, v, true); break;
      case 'I': view.setUint32(o, v, true); break;
      case 'i': view.setInt32(o, v, true); break;
    }
    o += SIZES[c];
  });
  return out;
}

export function concat(...parts) {
  const out = new Uint8Array(parts.reduce((n, p) => n + p.length, 0));
  let o = 0;
  for (const p of parts) { out.set(p, o); o += p.length; }
  return out;
}

const encoder = new TextEncoder();
const decoder = new TextDecoder();
export const bytesOf = (text) => encoder.encode(text);
export const textOf = (bytes) => decoder.decode(bytes);

// -- The link -----------------------------------------------------------------

/**
 * Commands and events over a transport: an object with write(Uint8Array),
 * close(), and the callbacks onData(Uint8Array) and onClose() that the link
 * sets.
 */
export class Link {
  constructor(transport, { timeoutMs = 500, retries = 3 } = {}) {
    this.transport = transport;
    this.timeoutMs = timeoutMs;
    this.retries = retries;
    this.seq = 0;
    this.pending = null;
    this.chain = Promise.resolve();
    this.decoder = new SlipDecoder();
    this.listeners = new Map();
    this.onText = null;
    this.onClose = null;
    this.closed = false;
    transport.onData = (data) => this.receive(data);
    transport.onClose = () => this.gone();
  }

  on(type, fn) {
    if (!this.listeners.has(type)) this.listeners.set(type, new Set());
    this.listeners.get(type).add(fn);
    return () => this.listeners.get(type).delete(fn);
  }

  receive(data) {
    for (const raw of this.decoder.feed(data)) {
      const parsed = parseFrame(raw);
      if (!parsed) {
        if (this.onText) this.onText(textOf(raw));
        continue;
      }
      const [type, seq, payload] = parsed;
      if (type & RESPONSE) {
        const p = this.pending;
        if (p && type === (p.cmd | RESPONSE) && seq === p.seq) p.resolve(payload);
      } else {
        for (const fn of this.listeners.get(type) || []) fn(payload);
      }
    }
  }

  gone() {
    if (this.closed) return;
    this.closed = true;
    if (this.pending) this.pending.reject(new LinkError('disconnected'));
    if (this.onClose) this.onClose();
  }

  /** Send a command, resolve with the response payload after the status. */
  command(cmd, payload = new Uint8Array(0), timeoutMs = this.timeoutMs) {
    const run = () => this.exchange(cmd, payload, timeoutMs);
    const result = this.chain.then(run, run);
    this.chain = result.catch(() => {});
    return result;
  }

  async exchange(cmd, payload, timeoutMs) {
    for (let attempt = 0; attempt < this.retries; attempt++) {
      if (this.closed) throw new LinkError('disconnected');
      this.seq = (this.seq % 255) + 1;
      const seq = this.seq;
      const response = new Promise((resolve, reject) => {
        const timer = setTimeout(() => resolve(null), timeoutMs);
        this.pending = {
          cmd, seq, reject,
          resolve: (p) => { clearTimeout(timer); resolve(p); },
        };
      });
      await this.transport.write(slipEncode(buildFrame(cmd, seq, payload)));
      const data = await response;
      this.pending = null;
      if (data === null) continue;
      const status = new Int8Array(data.buffer, data.byteOffset, 1)[0];
      if (status < 0) {
        throw new LinkError(STATUS_NAMES[-status] || `error ${status}`, status);
      }
      return data.subarray(1);
    }
    throw new LinkError('no response from the radio');
  }

  async close() {
    this.closed = true;
    await this.transport.close();
  }

  // -- Requests ---------------------------------------------------------------

  async ping() {
    const r = await this.command(CMD.PING);
    const [version, max] = unpack('BH', r);
    return { version, max, name: textOf(r.subarray(3)).replace(/\0+$/, '') };
  }

  async status() { return parseStatus(await this.command(CMD.STATUS)); }

  setEvents(mask) { return this.command(CMD.SET_EVENTS, Uint8Array.of(mask)); }
  setFreq(rx, tx = 0) { return this.command(CMD.SET_FREQ, pack('II', rx, tx)); }
  setMode(mode) { return this.command(CMD.SET_MODE, Uint8Array.of(MODES[mode])); }
  setPower(mw) { return this.command(CMD.SET_POWER, pack('I', mw)); }
  setBandwidth(wide) { return this.command(CMD.SET_BANDWIDTH, Uint8Array.of(wide ? 1 : 0)); }
  setSquelch(dbm) { return this.command(CMD.SET_SQUELCH, pack('b', dbm)); }
  setDmr(cc, ts) { return this.command(CMD.SET_DMR, Uint8Array.of(cc, ts)); }
  // Kind: 0 the channel's contact, 1 talkgroup, 2 private call
  setDmrTarget(kind, id) {
    return this.command(CMD.SET_DMR, Uint8Array.of(kind, id & 0xFF,
      (id >> 8) & 0xFF, (id >> 16) & 0xFF, 0));
  }
  ptt(on) { return this.command(CMD.PTT, Uint8Array.of(on ? 1 : 0)); }
  requestScreen() { return this.command(CMD.SCREEN); }

  key(mask, long = false) {
    return this.command(CMD.KEY, pack('IB', mask, long ? 1 : 0));
  }

  /** Press the keys by name: down, then up. */
  async press(name, long = false) {
    await this.key(KEYS[name], long);
    await this.key(0, false);
  }

  async memory() {
    const [size, free, lowest] = unpack('III', await this.command(CMD.MEMORY));
    return { size, free, lowest };
  }

  async stacks() {
    const r = await this.command(CMD.STACKS);
    const out = [];
    for (let i = 0; i + 16 <= r.length; i += 16) {
      const [size, free] = unpack('II', r, i + 8);
      out.push({ name: textOf(r.subarray(i, i + 8)).replace(/\0+$/, ''), size, free });
    }
    return out;
  }

  async crash() { return textOf(await this.command(CMD.CRASH_REPORT)); }

  /** The trace kept across a reset, a frame at a time. */
  async trace() {
    let text = '', first = 0;
    for (;;) {
      const part = textOf(await this.command(CMD.TRACE, Uint8Array.of(first)));
      const n = part.split('\n').filter((l) => l.startsWith('b')).length;
      text += part;
      if (n === 0) return text;
      first += n;
    }
  }

  // -- File system ------------------------------------------------------------

  async fsInfo() {
    const [block, count, used] = unpack('III', await this.command(
      CMD.FS_INFO, new Uint8Array(0), 3000));
    return { block, count, used };
  }

  async fsList(path = '/') {
    const raw = fsPath(path), entries = [];
    for (;;) {
      const r = await this.command(CMD.FS_LIST,
        concat(pack('H', entries.length), raw), 3000);
      if (!r.length) return entries;
      for (let i = 0; i < r.length;) {
        const [type, size, n] = unpack('BIB', r, i);
        entries.push({ type, size, isDir: type === FS_TYPE_DIR,
          name: textOf(r.subarray(i + 6, i + 6 + n)) });
        i += 6 + n;
      }
    }
  }

  async fsStat(path) {
    const [type, size] = unpack('BI', await this.command(CMD.FS_STAT, fsPath(path)));
    return { type, size, isDir: type === FS_TYPE_DIR };
  }

  /** The file as Uint8Array; onProgress(done) is called per chunk. */
  async fsRead(path, onProgress) {
    const raw = fsPath(path), chunks = [];
    let total = 0;
    for (;;) {
      const r = await this.command(CMD.FS_READ,
        concat(pack('IH', total, FS_READ_MAX), raw), 2000);
      chunks.push(r.slice());
      total += r.length;
      if (onProgress) onProgress(total);
      if (r.length < FS_READ_MAX) return concat(...chunks);
    }
  }

  async fsWrite(path, data, onProgress) {
    const raw = fsPath(path);
    const head = concat(Uint8Array.of(raw.length), raw);
    let offset = 0;
    for (;;) {
      const chunk = data.subarray(offset, offset + FS_WRITE_MAX);
      try {
        await this.command(CMD.FS_WRITE, concat(pack('I', offset), head, chunk), 3000);
      } catch (err) {
        // A response lost and the command sent again: the first one wrote
        if (!(err.status === -22 && offset > 0 &&
              (await this.fsStat(path)).size === offset + chunk.length)) throw err;
      }
      offset += chunk.length;
      if (onProgress) onProgress(offset);
      if (offset >= data.length) return;
    }
  }

  /** Through a temporary name, so a cut transfer never replaces the file. */
  async fsPut(path, data, onProgress) {
    await this.fsWrite(path + '~', data, onProgress);
    await this.fsRename(path + '~', path);
  }

  fsRename(a, b) {
    return this.command(CMD.FS_RENAME, concat(fsPath(a), Uint8Array.of(0), fsPath(b)), 3000);
  }
  fsRemove(path) { return this.command(CMD.FS_REMOVE, fsPath(path), 3000); }
  fsMkdir(path) { return this.command(CMD.FS_MKDIR, fsPath(path), 3000); }

  async fsRemoveTree(path) {
    if ((await this.fsStat(path)).isDir) {
      for (const e of await this.fsList(path)) {
        await this.fsRemoveTree(fsJoin(path, e.name));
      }
    }
    await this.fsRemove(path);
  }

  // -- Configuration ------------------------------------------------------------

  /** Refused while the radio transmits: asked again until it ended. */
  async configCommand(payload, timeout, waitMs = 60000, pollMs = 500) {
    const deadline = Date.now() + waitMs;
    for (;;) {
      try {
        return await this.command(CMD.CONFIG, payload, timeout);
      } catch (err) {
        if (err.status !== -16) throw err;
        if (Date.now() > deadline)
          throw new LinkError('the radio still transmits: try again', -16);
      }
      await new Promise((resolve) => setTimeout(resolve, pollMs));
    }
  }

  /** settings.ini applied again: {applied, skipped, first}. */
  async configReload() {
    const [applied, skipped, first] = unpack('HHH',
      await this.configCommand(Uint8Array.of(0), 3000));
    return { applied, skipped, first };
  }

  configExport() { return this.command(CMD.CONFIG, Uint8Array.of(1), 60000); }

  async configImport(mask = 7) {
    const [applied, skipped, first] = unpack('HHH',
      await this.configCommand(Uint8Array.of(2, mask), 60000));
    return { applied, skipped, first };
  }

  // -- Recorder, event log, scope ------------------------------------------------

  async recorderStatus() {
    const r = await this.command(CMD.RECORDER, Uint8Array.of(0));
    const [state, flags, frames, dropped, n] = unpack('BBIIB', r);
    return { state, flags, frames, dropped, name: textOf(r.subarray(11, 11 + n)) };
  }
  recorder(op, text = '') {
    return this.command(CMD.RECORDER, concat(Uint8Array.of(op), bytesOf(text)));
  }

  async logRecords(first, count) {
    const r = await this.command(CMD.LOG, concat(Uint8Array.of(1), pack('IB', first, count)));
    return parseLogRecords(r);
  }
  async logInfo() {
    const [count, appended, dropped, on] = unpack('IIIB', await this.command(CMD.LOG, Uint8Array.of(0)));
    return { count, appended, dropped, on };
  }
  async lastHeard() {
    return parseLogRecords(await this.command(CMD.LOG, Uint8Array.of(2)));
  }
  logEvents(on) { return this.command(CMD.LOG, Uint8Array.of(5, on ? 1 : 0)); }

  scope(op, payload = new Uint8Array(0)) {
    const ops = { get: 0, start: 1, stop: 2, set: 3, listen: 4, read: 5, events: 6 };
    return this.command(CMD.SCOPE, concat(Uint8Array.of(ops[op]), payload));
  }
}

export function fsPath(path) {
  const raw = bytesOf(path);
  if (path[0] !== '/' || raw.length > 127) {
    throw new LinkError(`${path}: paths start with / and have up to 127 bytes`);
  }
  return raw;
}

export function fsJoin(dir, name) { return dir.replace(/\/+$/, '') + '/' + name; }

// -- Decoding -----------------------------------------------------------------

export function parseStatus(p) {
  const v = unpack('BBIIhIBIBBIBIB', p);
  const names = ['mode', 'op', 'rx', 'tx', 'rssi', 'power', 'bandwidth',
    'dmr_id', 'cc', 'ts', 'dst', 'call', 'caller', 'events'];
  const st = Object.fromEntries(names.map((n, i) => [n, v[i]]));
  if (p.length >= 33 + 5) {   // 33 bytes above, then raw RSSI and squelch
    const [raw, squelch, ovhf, ouhf] = unpack('hbbb', p, 33);
    Object.assign(st, { raw_rssi: raw, squelch, offset_vhf: ovhf, offset_uhf: ouhf });
  }
  // Hz above rx and tx that the radio shows, 0 without a converter
  st.converter = (p.length >= 42) ? 100 * unpack('i', p, 38)[0] : 0;
  return st;
}

/**
 * Rows of a screen event: [{y, pixels}], pixels RGB565 values or 0/1,
 * and the screen size.
 */
export function decodeScreen(p) {
  const [fmt, width, height, first, rows] = unpack('BHHHB', p);
  const rowsOut = [];
  let pos = 8;
  for (let row = 0; row < rows; row++) {
    const pixels = new Uint16Array(width);
    if (fmt === 1) {
      for (let x = 0; x < width; x++) pixels[x] = (p[pos + (x >> 3)] >> (x & 7)) & 1;
      pos += width >> 3;
    } else {
      let x = 0;
      while (x < width) {
        const count = p[pos], value = p[pos + 1] | (p[pos + 2] << 8);
        pos += 3;
        pixels.fill(value, x, x + count);
        x += count;
      }
    }
    rowsOut.push({ y: first + row, pixels });
  }
  return { fmt, width, height, rows: rowsOut };
}

const NO_LEVEL = -128;

export function parseSweep(p) {
  const [seq, first, step, bins] = unpack('IIIB', p);
  const levels = [], freqs = [];
  for (let i = 0; i < bins; i++) {
    const v = new Int8Array(p.buffer, p.byteOffset + 13 + i, 1)[0];
    levels.push(v === NO_LEVEL ? null : v);
    freqs.push(first + i * step);
  }
  return { seq, first, step, freqs, levels };
}

export function parseLogRecords(p) {
  const out = [];
  for (let i = 0; i < p[0]; i++) {
    const r = p.subarray(1 + i * 32, 33 + i * 32);
    const [time, freq, length] = unpack('IIH', r);
    out.push({ time, freq, length, kind: r[10], mode: r[11],
      rssi: new Int8Array(r.buffer, r.byteOffset + 12, 1)[0], extra: r[13],
      src: textOf(r.subarray(14, 23)).replace(/\0.*$/s, ''),
      dst: textOf(r.subarray(23, 32)).replace(/\0.*$/s, '') });
  }
  return out;
}

export function logTime(t) {
  if (!t) return 'unknown time';
  const p = (n) => String(n).padStart(2, '0');
  return `${2000 + (t >> 26)}-${p((t >> 22) & 15)}-${p((t >> 17) & 31)} ` +
    `${p((t >> 12) & 31)}:${p((t >> 6) & 63)}:${p(t & 63)}`;
}

export const LOG_KINDS = { 1: 'TX', 2: 'RX', 3: 'MSG' };

export function rgb565(v) {
  const r = (v >> 11) & 31, g = (v >> 5) & 63, b = v & 31;
  return [(r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2)];
}

/** Tiny CSV (RFC 4180) parser and writer, for the codeplug files. */
export function parseCsv(text) {
  const rows = [];
  let row = [], field = '', quoted = false;
  for (let i = 0; i < text.length; i++) {
    const c = text[i];
    if (quoted) {
      if (c === '"' && text[i + 1] === '"') { field += '"'; i++; }
      else if (c === '"') quoted = false;
      else field += c;
    } else if (c === '"') quoted = true;
    else if (c === ',') { row.push(field); field = ''; }
    else if (c === '\n' || c === '\r') {
      if (c === '\r' && text[i + 1] === '\n') i++;
      row.push(field); field = '';
      rows.push(row); row = [];
    } else field += c;
  }
  if (field !== '' || row.length) { row.push(field); rows.push(row); }
  return rows.filter((r) => !(r.length === 1 && r[0] === ''));
}

export function toCsv(rows) {
  const q = (f) => (/[",\r\n]|^\s|\s$/.test(f) ? '"' + f.replace(/"/g, '""') + '"' : f);
  return rows.map((r) => r.map((f) => q(String(f ?? ''))).join(',')).join('\r\n') + '\r\n';
}
