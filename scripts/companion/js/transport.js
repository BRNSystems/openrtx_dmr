// SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Transports of the host link: the bytes of the serial stream, from the
// browser's Web Serial, or from `rtxctl.py serve` over a WebSocket.

export const hasWebSerial = () => 'serial' in navigator;

/** Web Serial (Chrome, Edge): WebUSB cannot claim a CDC-ACM interface. */
export class SerialTransport {
  static async open() {
    const port = await navigator.serial.requestPort();
    await port.open({ baudRate: 115200, bufferSize: 65536 });
    return new SerialTransport(port);
  }

  constructor(port) {
    this.port = port;
    this.onData = () => {};
    this.onClose = () => {};
    this.writer = port.writable.getWriter();
    this.reader = port.readable.getReader();
    this.name = 'USB serial';
    this.loop();
  }

  async loop() {
    try {
      for (;;) {
        const { value, done } = await this.reader.read();
        if (done) break;
        if (value) this.onData(value);
      }
    } catch (err) { /* the radio was unplugged */ }
    this.onClose();
  }

  write(data) { return this.writer.write(data); }

  async close() {
    try { await this.reader.cancel(); } catch (e) { /* closed */ }
    try { this.reader.releaseLock(); } catch (e) { /* closed */ }
    try { await this.writer.close(); } catch (e) { /* closed */ }
    try { await this.port.close(); } catch (e) { /* closed */ }
  }
}

/** The bridge of `rtxctl.py serve`. */
export class WebSocketTransport {
  static open(url) {
    return new Promise((resolve, reject) => {
      const ws = new WebSocket(url);
      ws.binaryType = 'arraybuffer';
      ws.onopen = () => resolve(new WebSocketTransport(ws));
      ws.onerror = () => reject(new Error(
        'cannot open the bridge: is the radio port free (one client at a time)?'));
    });
  }

  constructor(ws) {
    this.ws = ws;
    this.onData = () => {};
    this.onClose = () => {};
    this.name = 'rtxctl bridge';
    ws.onmessage = (e) => this.onData(new Uint8Array(e.data));
    ws.onclose = () => this.onClose();
  }

  async write(data) { this.ws.send(data); }

  async close() { this.ws.close(); }
}

export async function bridgeInfo() {
  try {
    const r = await fetch('/api/info', { cache: 'no-store' });
    if (r.ok) return await r.json();
  } catch (e) { /* served as plain files, or a file:// page */ }
  return null;
}

export function bridgeUrl() {
  return (location.protocol === 'https:' ? 'wss://' : 'ws://') + location.host + '/ws';
}
