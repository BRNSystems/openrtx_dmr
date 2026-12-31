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
  STACKS: 0x0B, SET_SQUELCH: 0x0D, SEND_SMS: 0x10, SEND_DMR_DATA: 0x11,
  SEND_DMR_BURSTS: 0x12, KEY: 0x20, SCREEN: 0x21, PTT: 0x22,
  AUDIO: 0x23, NVM_INFO: 0x30, NVM_READ: 0x31, FS_INFO: 0x50, FS_LIST: 0x51, FS_STAT: 0x52, FS_READ: 0x53,
  FS_WRITE: 0x54, FS_REMOVE: 0x55, FS_MKDIR: 0x56, FS_RENAME: 0x57,
  SET_BANDWIDTH: 0x5B, NET: 0x5C, SCAN: 0x60, DUAL: 0x61, SCOPE: 0x62,
  FOX: 0x63, SSTV: 0x64, LOG: 0x66, SHIFT: 0x67, M17: 0x68, CONFIG: 0x69,
  RECORDER: 0x6A, TRACE: 0x6B, KISS: 0x6C, XFER: 0x6D, SCRIPT: 0x6E,
  CHANNEL: 0x6F, SONDE: 0x70, OOK: 0x72,
};

export const EVT = {
  MESSAGE: 0x40, SCREEN: 0x44, AUDIO: 0x45, SCAN: 0x46, SCOPE: 0x47,
  SSTV: 0x49, LOG: 0x4A, DUAL: 0x4B, RECORDER: 0x4D, KISS: 0x4E,
};

export const EVENTS = { MESSAGES: 1, SCREEN: 8, AUDIO: 16, SCAN: 32, DUAL: 64 };

export const MODES = {
  fm: 1, dmr: 2, m17: 3, rtty: 4, pocsag: 5, ook: 6, aprs: 7, cw: 8,
  sstv: 9, dmr2: 10, ysf: 11, sonde: 13,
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
  1: 'not allowed now: TX is disabled, or not in the right mode', 2: 'no such file or area',
  5: 'error', 9: 'file not open for that', 11: 'try again', 12: 'out of memory',
  13: 'refused: over the network this needs the serial port or a password',
  16: 'busy: the radio transmits, or is still at the last thing', 17: 'file exists', 19: 'no file system on the radio',
  20: 'not a directory', 21: 'is a directory', 22: 'invalid argument',
  27: 'file too large', 28: 'file system full', 34: 'out of range',
  36: 'name too long', 39: 'directory not empty', 74: 'broken data',
  90: 'text or file too long', 95: 'not supported by this radio',
  99: 'no DMR ID set', 100: 'no network', 107: 'no connection open',
  110: 'the repeater or radio did not answer', 125: 'canceled',
};

export const FS_READ_MAX = 512;
export const FS_WRITE_MAX = 256;
export const FS_TYPE_DIR = 2;
export const AUDIO_SAMPLES = 160;
export const PTT_KEEPALIVE_MS = 1000;

export class LinkError extends Error {
  constructor(message, status = 0, data = new Uint8Array(0)) {
    super(message);
    this.status = status;
    this.data = data;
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

// -- What transmits -------------------------------------------------------------

/**
 * Whether a command makes the radio transmit, or may do so by its settings.
 * The link refuses these while its owner does not allow transmitting.
 */
export function transmits(cmd, payload = new Uint8Array(0)) {
  const op = payload[0];
  switch (cmd) {
    case CMD.SEND_SMS: case CMD.SEND_DMR_DATA: case CMD.SEND_DMR_BURSTS:
    case CMD.AUDIO:
      return true;
    case CMD.PTT: return op !== 0;
    case CMD.SSTV: return op === SSTV_SEND;
    case CMD.RECORDER: return op === REC.SEND;
    case CMD.XFER: return op === XFER.SEND || op === XFER.SHARE;
    case CMD.KISS: return op === KISS_SEND;
    case CMD.NET: return op === 0 || op === 3;               // open, write
    case CMD.M17: return (op === 1 && payload[1] === 2)      // BERT, sending
      || (op === 3 && payload[2] !== 0);                     // not "with the PTT"
    default: return false;
  }
}

const SSTV_SEND = 5;
const KISS_SEND = 2;
export const REC = { STATUS: 0, RECORD: 1, STOP: 2, PLAY: 3, PAUSE: 4, SEND: 5 };
export const XFER = { SEND: 0, STATUS: 1, CANCEL: 2, ZONE_OUT: 3, ZONE_IN: 4, SHARE: 5 };
const SCRIPT = { STATUS: 0, LIST: 1, START: 2, CHECK: 3, STOP: 4, AUTOSTART: 5,
  CLEAR: 6, OUTPUT: 7 };
const TX_TIMEOUT_MS = 3000;
const CODEPLUG_TIMEOUT_MS = 300000;   // A large codeplug, read or written whole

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
    this.txAllowed = () => false;   // Set by the page: "Allow transmit"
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

  /**
   * Send a command, resolve with the response payload after the status. One
   * that must not run twice is sent once only, as are those that transmit.
   */
  command(cmd, payload = new Uint8Array(0), timeoutMs = this.timeoutMs, once = false) {
    const run = () => {
      // Looked at as it is sent: it may have waited behind others
      if (transmits(cmd, payload)) {
        if (!this.txAllowed()) throw new LinkError('transmitting is not allowed: turn on Allow transmit');
        if (cmd !== CMD.PTT) return this.exchange(cmd, payload, Math.max(timeoutMs, TX_TIMEOUT_MS), 1);
      }
      return this.exchange(cmd, payload, timeoutMs, once ? 1 : this.retries);
    };
    const result = this.chain.then(run);
    this.chain = result.catch(() => {});
    return result;
  }

  async exchange(cmd, payload, timeoutMs, tries) {
    for (let attempt = 0; attempt < tries; attempt++) {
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
        throw new LinkError(STATUS_NAMES[-status] || `error ${status}`, status, data.slice(1));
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
      // A chunk that is not full, maybe empty, has the radio store the file
      if (chunk.length < FS_WRITE_MAX) return;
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
  /** The file, null when it is not there. */
  async fsReadOrNull(path, onProgress) {
    try { return await this.fsRead(path, onProgress); } catch (err) {
      if (err.status === -2) return null;
      throw err;
    }
  }

  /** Create the directory of a path, and those above it, if missing. */
  async fsParent(path) {
    const parts = path.split('/').slice(1, -1);
    let dir = '';
    for (const p of parts) {
      dir += '/' + p;
      try { await this.fsMkdir(dir); } catch (err) { if (err.status !== -17) throw err; }
    }
  }

  /** fsPut() into a directory that may be missing. */
  async fsStore(path, data, onProgress) {
    await this.fsParent(path);
    await this.fsPut(path, data, onProgress);
  }

  /** Entries of a directory, none when it is not there. */
  async fsListOrEmpty(path) {
    try { return await this.fsList(path); } catch (err) {
      if (err.status === -2) return [];
      throw err;
    }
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
  async configCommand(payload, timeout, waitMs = 60000, pollMs = 500, once = false) {
    const deadline = Date.now() + waitMs;
    for (;;) {
      try {
        return await this.command(CMD.CONFIG, payload, timeout, once);
      } catch (err) {
        if (err.status !== -16) throw err;
        if (Date.now() > deadline)
          throw new LinkError('the radio transmits or is saving: try again', -16);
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

  configExport() { return this.command(CMD.CONFIG, Uint8Array.of(1), CODEPLUG_TIMEOUT_MS, true); }

  /** Set one setting, by its name in settings.ini, to a value as text. */
  configSet(name, value) {
    return this.command(CMD.CONFIG, concat(Uint8Array.of(4), bytesOf(`${name}\0${value}`)), 3000);
  }

  /** Have the radio write what was changed on it to settings.ini. */
  async configSave() {
    for (let i = 0; i < 50; i++) {
      try {
        const r = await this.command(CMD.CONFIG, Uint8Array.of(3), 3000);
        if (r[0] === 0) return;
      } catch (err) {
        if (err.status === -95 || err.status === -22) return;   // Older firmware
        if (err.status !== -16) throw err;
      }
      await new Promise((done) => setTimeout(done, 100));
    }
    throw new LinkError('the radio did not save its settings (not while sending or scanning): try again');
  }

  async configImport(mask = 7) {
    const [applied, skipped, first] = unpack('HHH',
      await this.configCommand(Uint8Array.of(2, mask), CODEPLUG_TIMEOUT_MS, 60000, 500, true));
    return { applied, skipped, first };
  }

  // -- Messages, pictures --------------------------------------------------------

  /** payload: as buildMessage() of messages.js makes it. It transmits. */
  sendMessage(payload) { return this.command(CMD.SEND_SMS, payload); }

  async sstvStatus() { return parseSstvStatus(await this.command(CMD.SSTV, Uint8Array.of(0))); }
  /** A row of the screen, RGB565: of the picture while it is shown. */
  async sstvRow(y) {
    const r = await this.command(CMD.SSTV, Uint8Array.of(1, y));
    const px = new Uint16Array((r.length - 16) >> 1);
    for (let i = 0; i < px.length; i++) px[i] = r[16 + 2 * i] | (r[17 + 2 * i] << 8);
    return px;
  }
  /** Send a bitmap of the radio's files. It transmits. */
  sstvSend(path) { return this.command(CMD.SSTV, concat(Uint8Array.of(SSTV_SEND), fsPath(path))); }

  // -- File transfer to another radio -------------------------------------------------

  async xferStatus() {
    const r = await this.command(CMD.XFER, Uint8Array.of(XFER.STATUS));
    const [state, direction, chunk, count, retries, error, peer] = unpack('BBHHBhI', r);
    return { state: ['idle', 'active', 'done', 'failed'][state] || String(state),
      direction: direction ? 'receive' : 'send', chunk, count, retries, error, peer,
      name: textOf(r.subarray(17)) };
  }
  /** Send a file of the radio to a DMR ID, or to a talkgroup. It transmits. */
  xferSend(id, path, group = false, spare = 50) {
    const head = group ? concat(Uint8Array.of(XFER.SHARE), pack('IB', id, spare))
      : concat(Uint8Array.of(XFER.SEND), pack('I', id));
    return this.command(CMD.XFER, concat(head, fsPath(path)));
  }
  xferCancel() { return this.command(CMD.XFER, Uint8Array.of(XFER.CANCEL)); }
  async zoneExport(number) {
    return textOf(await this.command(CMD.XFER,
      concat(Uint8Array.of(XFER.ZONE_OUT), pack('H', number - 1)), 5000, true));
  }
  async zoneImport(path) {
    const [added, reused, skipped, zone] = unpack('HHHH', await this.command(CMD.XFER,
      concat(Uint8Array.of(XFER.ZONE_IN), fsPath(path)), 5000, true));
    return { added, reused, skipped, zone };
  }

  // -- Scripts on the radio --------------------------------------------------------------

  async script(op, payload = new Uint8Array(0)) {
    try {
      // Not sent twice: a start would then find the script running
      return await this.command(CMD.SCRIPT, concat(Uint8Array.of(op), payload), 5000, true);
    } catch (err) {
      if (!err.data || err.data.length < 2) throw err;
      const line = err.data[0] | (err.data[1] << 8);
      const text = textOf(err.data.subarray(2));
      throw new LinkError(line ? `line ${line}: ${text}` : text, err.status);
    }
  }
  async scriptStatus() {
    const [running, boot, crashed, tx] = await this.script(SCRIPT.STATUS);
    return { running, boot: !!boot, crashed: !!crashed, tx: !!tx };
  }
  async scriptList() {
    const out = [];
    for (;;) {
      try {
        const r = await this.script(SCRIPT.LIST, pack('H', out.length));
        out.push({ name: textOf(r.subarray(2)), running: !!r[0], autostart: !!r[1] });
      } catch (err) {
        if (err.status === -2) return out;
        throw err;
      }
    }
  }
  /** Refused without "Allow transmit" when scripts may transmit on the radio. */
  async scriptStart(name) {
    if (!this.txAllowed() && (await this.scriptStatus()).tx) {
      throw new LinkError('scripts may transmit on this radio: turn on Allow transmit to start one');
    }
    return this.script(SCRIPT.START, bytesOf(name));
  }
  scriptCheck(name) { return this.script(SCRIPT.CHECK, bytesOf(name)); }
  scriptStop(name = '') { return this.script(SCRIPT.STOP, bytesOf(name)); }
  scriptAutostart(name, on) {
    return this.script(SCRIPT.AUTOSTART, concat(Uint8Array.of(on ? 1 : 0), bytesOf(name)));
  }
  scriptClear() { return this.script(SCRIPT.CLEAR); }
  /** What scripts wrote since a position: {position, text}. */
  async scriptOutput(position) {
    const r = await this.script(SCRIPT.OUTPUT, pack('I', position));
    return { position: unpack('I', r)[0], text: textOf(r.subarray(4)) };
  }

  // -- Receiving ---------------------------------------------------------------------------

  channel(number) { return this.onMain(this.command(CMD.CHANNEL, pack('H', number - 1))); }

  /** What the radio only does while it shows the channel it is on. */
  async onMain(command) {
    try { return await command; } catch (err) {
      if (err.status !== -1) throw err;
      throw new LinkError('the radio must show its main screen, with a channel and not the VFO (page Screen)', err.status);
    }
  }

  async scanStatus() { return parseScanStatus(await this.command(CMD.SCAN, Uint8Array.of(0))); }
  /** list 'mem' or 'vfo', the latter from and to in Hz or 0, 0. */
  async scanStart(list, from = 0, to = 0) {
    const vfo = list === 'vfo';
    try {
      return await this.command(CMD.SCAN, concat(Uint8Array.of(1, vfo ? 1 : 0),
        from && to ? pack('II', from, to) : new Uint8Array(0)));
    } catch (err) {
      if (err.status !== -1) throw err;
      throw new LinkError(`the radio must show its main screen, with ${vfo ? 'the VFO' : 'a channel'} (page Screen)`, err.status);
    }
  }
  scanStop() { return this.command(CMD.SCAN, Uint8Array.of(2)); }
  scanDelete() { return this.command(CMD.SCAN, Uint8Array.of(3)); }

  async dualStatus() { return parseDualStatus(await this.command(CMD.DUAL, Uint8Array.of(0))); }
  dualSide(b) { return this.command(CMD.DUAL, Uint8Array.of(1, b ? 1 : 0)); }
  dualWatch(on) { return this.command(CMD.DUAL, Uint8Array.of(2, on ? 1 : 0)); }

  async foxState() { return parseFoxState(await this.command(CMD.FOX, Uint8Array.of(0))); }
  fox(op) { return this.command(CMD.FOX, Uint8Array.of({ start: 1, stop: 2, reset: 3 }[op])); }

  async shiftState() {
    const [region, auto, direction, rx, tx, offset, bandShift, usual] = unpack('BBBIIIiI',
      await this.command(CMD.SHIFT, Uint8Array.of(0)));
    return { region: region + 1, auto, direction, rx, tx, offset, bandShift, usual };
  }
  setShift(direction, offset) {
    return this.command(CMD.SHIFT, concat(Uint8Array.of(1, direction), pack('I', offset)));
  }

  async m17Status() { return parseM17Status(await this.command(CMD.M17, Uint8Array.of(0))); }
  m17Dest(call) { return this.command(CMD.M17, concat(Uint8Array.of(4), bytesOf(call))); }
  m17Bert(mode) { return this.command(CMD.M17, Uint8Array.of(1, mode)); }
  m17BertClear() { return this.command(CMD.M17, Uint8Array.of(2)); }
  /** 0 link, 1 unlink, 2 info, 3 echo; when 0 goes out with the next PTT. */
  m17Command(command, when, module = '', reflector = '') {
    return this.command(CMD.M17, concat(Uint8Array.of(3, command, when), bytesOf(module + reflector)));
  }

  /** The weather balloons heard, the last first. Only in the mode SONDE. */
  sondes() { return this.indexed((i) => this.command(CMD.SONDE, Uint8Array.of(i)), parseSonde); }
  /** The remotes and sensors heard, the last first. Only in the mode OOK. */
  ookHeard() { return this.indexed((i) => this.command(CMD.OOK, Uint8Array.of(1, i)), parseOok); }
  ookClear() { return this.command(CMD.OOK, Uint8Array.of(7)); }
  async ookStatus() {
    const [noise, level, carrier, , devices] = unpack('HhBBB', await this.command(CMD.OOK, Uint8Array.of(0)));
    return { noise, level, carrier: !!carrier, devices };
  }

  async indexed(ask, parse) {
    const out = [];
    try {
      while (out.length < 256) out.push(parse(await ask(out.length)));
    } catch (err) {
      if (err.status !== -2) throw err;
    }
    return out;
  }

  /** Received AX.25 frames as EVT.KISS, in the mode APRS. */
  kiss(on) { return this.command(CMD.KISS, Uint8Array.of(on ? 0 : 1)); }

  /** Addresses of the radio and its PC: [[name, value]]. */
  async netAddresses() {
    return this.indexed((i) => this.command(CMD.NET, Uint8Array.of(5, i)),
      (r) => { const [name, ...value] = textOf(r).split('\0'); return [name, value.join(' ')]; });
  }

  // -- Memory areas, for a backup ----------------------------------------------------------

  nvmAreas() {
    let n = 0;
    return this.indexed((i) => this.command(CMD.NVM_INFO, Uint8Array.of(i)), (r) => {
      const [size, eraseSize, flags] = unpack('IIB', r);
      return { index: n++, name: textOf(r.subarray(9)), size, eraseSize, flags };
    });
  }
  async nvmRead(area, onProgress) {
    const out = new Uint8Array(area.size);
    for (let at = 0; at < area.size;) {
      const r = await this.command(CMD.NVM_READ,
        pack('BIH', area.index, at, Math.min(512, area.size - at)));
      if (!r.length) throw new LinkError(`${area.name}: short read`);
      out.set(r, at);
      at += r.length;
      if (onProgress) onProgress(at);
    }
    return out;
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

const cstr = (bytes) => textOf(bytes).replace(/\0.*$/s, '');

export function parseSstvStatus(p) {
  const [flags, vis, pictures, rows, last] = unpack('BBHHH', p);
  return { shown: !!(flags & 1), receiving: !!(flags & 2), supported: !!(flags & 4),
    vis, pictures, rows, last, mode: cstr(p.subarray(8, 16)) };
}

export function parseScanStatus(p) {
  const [state, flags, position, channel, freq, deleted, skipped] = unpack('BBIHIBB', p);
  return { state: ['idle', 'seeking', 'stopped'][state] || String(state),
    list: flags & 1 ? 'vfo' : 'channels', priority: !!(flags & 2), position,
    channel: channel === 0xFFFF ? null : channel + 1, freq, deleted, skipped };
}

export function parseDualStatus(p) {
  const v = unpack('BBBBBBHHBHIIB', p);
  return { side: 'AB'[v[0] & 1], on: !!v[1], stay: !!v[2], away: !!v[3], count: v[5],
    otherMem: !!v[8], otherIndex: v[9], otherRx: v[10], otherTx: v[11], otherMode: v[12] };
}

export function parseFoxState(p) {
  const v = unpack('BBBhbHHHBhBiiIH', p);
  return { active: !!v[0], beep: !!v[1], level: v[3], squelch: v[4], pitch: v[5],
    max: v[8] ? v[9] : null,
    position: v[10] ? { lat: v[11] / 1e6, lon: v[12] / 1e6 } : null,
    distance: v[13] === 0xFFFFFFFF ? null : v[13],
    bearing: v[14] === 0xFFFF ? null : v[14] };
}

export function parseM17Status(p) {
  const [bert, locked, frames, bits, errors, corrected] = unpack('BBIIII', p);
  const [send, length, busy] = p.subarray(38, 41);
  return { bert, locked: !!locked, frames, bits, errors, corrected,
    heard: cstr(p.subarray(18, 28)), dest: cstr(p.subarray(28, 38)), send, length, busy };
}

export function parseSonde(p) {
  const [age, a, b, frame, flags, satellites, battery, lat, lon, alt, climb, speed,
    heading, distance, bearing] = unpack('IIIHBBBiiihHHIH', p);
  void a; void b;
  return { age, serial: cstr(p.subarray(4, 12)), frame, satellites, battery: battery / 10,
    position: flags & 1 ? { lat: lat / 1e6, lon: lon / 1e6 } : null,
    encrypted: !!(flags & 2), inFlight: !!(flags & 4), falling: !!(flags & 8),
    altitude: alt, climb: climb / 100, kmh: speed * 0.036, heading,
    distance: distance === 0xFFFFFFFF ? null : distance,
    bearing: distance === 0xFFFFFFFF ? null : bearing };
}

export function parseOok(p) {
  const [age, repeats, kind, flags, id, temperature, pulse, channel, humidity] =
    unpack('IHBBIhHBB', p);
  return { age, repeats, kind, flags, id, temperature, pulse, channel, humidity,
    text: textOf(p.subarray(21)) };
}

const NO_LEVEL = -128;

export function parseSweep(p) {
  const [seq, first, step, bins] = unpack('IIIB', p);
  const levels = [], freqs = [];
  // Where the sweep goes on in the other band
  const [wrapBin, below, wrapHz] = p.length >= 13 + bins + 6 ? unpack('BBi', p, 13 + bins) : [0, 0, 0];
  for (let i = 0; i < bins; i++) {
    const v = new Int8Array(p.buffer, p.byteOffset + 13 + i, 1)[0];
    levels.push(v === NO_LEVEL ? null : v);
    freqs.push(first + i * step + (wrapHz && (i >= wrapBin) !== !!below ? wrapHz : 0));
  }
  return { seq, first, step, freqs, levels };
}

export function parseLogRecords(p) {
  const out = [];
  for (let i = 0; i < p[0]; i++) {
    const r = p.subarray(1 + i * 32, 33 + i * 32);
    const [time, freq, length] = unpack('IIH', r);
    // The top bit marks a frequency tuned behind a converter
    out.push({ time, freq: freq & 0x7FFFFFFF, converter: freq >= 0x80000000, length,
      kind: r[10], mode: r[11],
      rssi: new Int8Array(r.buffer, r.byteOffset + 12, 1)[0], extra: r[13],
      src: textOf(r.subarray(14, 23)).replace(/\0.*$/s, ''),
      dst: textOf(r.subarray(23, 32)).replace(/\0.*$/s, '') });
  }
  return out;
}

export function logTime(t) {
  if (!t) return 'unknown time';
  const p = (n) => String(n).padStart(2, '0');
  return `${2000 + (t >>> 26)}-${p((t >> 22) & 15)}-${p((t >> 17) & 31)} ` +
    `${p((t >> 12) & 31)}:${p((t >> 6) & 63)}:${p(t & 63)}`;
}

/** Mean level of a reception in dBm, null when the record has none. */
export function logAverage(r) {
  if ((MODE_NAMES[r.mode] || '').startsWith('DMR')) {
    const steps = (r.extra >> 4) & 7;
    return steps ? r.rssi - 2 * (steps - 1) : null;
  }
  return r.extra ? r.extra - 256 : null;
}

/** The record of an EVT.LOG, after the count of records. */
export const parseLogEvent = (p) => parseLogRecords(concat(Uint8Array.of(1), p.subarray(4, 36)))[0];

export const LOG_KINDS = { 1: 'TX', 2: 'RX', 3: 'MSG', 4: 'CRASH' };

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
