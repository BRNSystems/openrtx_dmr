// SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// node scripts/companion/test/hostlink.test.mjs
// Vectors of scripts/test_rtxctl.py.
import assert from 'node:assert/strict';
import {
  crc16, buildFrame, slipEncode, SlipDecoder, parseFrame, Link, CMD, RESPONSE,
  pack, unpack, parseStatus, decodeScreen, parseCsv, toCsv, bytesOf, concat,
} from '../js/hostlink.js';

const hex = (b) => Buffer.from(b).toString('hex');
let count = 0;
const test = async (name, fn) => { await fn(); count++; console.log('ok', name); };

await test('crc check value', () => assert.equal(crc16(bytesOf('123456789')), 0x31C3));

await test('frames match the radio', () => {
  assert.equal(hex(buildFrame(1, 1, new Uint8Array())), '01012310');
  assert.equal(hex(buildFrame(0x11, 7, Uint8Array.of(0xC0, 0xDB, 0))), '1107c0db00100c');
});

await test('slip matches the radio', () => {
  assert.equal(hex(slipEncode(Uint8Array.from(Buffer.from('01012310', 'hex')))), 'c001012310c0');
  assert.equal(hex(slipEncode(Uint8Array.from(Buffer.from('1107c0db00100c', 'hex')))),
    'c01107dbdcdbdd00100cc0');
});

await test('slip decoder across chunks', () => {
  const d = new SlipDecoder();
  const wire = Uint8Array.from(Buffer.from('c01107dbdcdbdd00100cc0', 'hex'));
  assert.deepEqual(d.feed(wire.subarray(0, 5)), []);
  const frames = d.feed(wire.subarray(5));
  assert.equal(hex(frames[0]), '1107c0db00100c');
  assert.deepEqual(parseFrame(frames[0]).slice(0, 2), [0x11, 7]);
});

await test('bad crc is not a frame', () => {
  assert.equal(parseFrame(Uint8Array.of(1, 1, 0, 0)), null);
});

await test('pack and unpack', () => {
  assert.deepEqual(unpack('BHIb', pack('BHIb', 7, 515, 70000, -5)), [7, 515, 70000, -5]);
});

await test('link: command, response, event, retry', async () => {
  const sent = [];
  const t = { write: async (d) => { sent.push(d); }, close: async () => {} };
  const link = new Link(t, { timeoutMs: 30 });
  const events = [];
  link.on(0x40, (p) => events.push(Array.from(p)));
  const respond = (seq, payload) => t.onData(slipEncode(
    buildFrame(CMD.PING | RESPONSE, seq, payload)));
  let p = link.command(CMD.PING);
  await new Promise((r) => setTimeout(r, 5));
  t.onData(slipEncode(buildFrame(0x40, 0, Uint8Array.of(9, 8))));
  respond(1, Uint8Array.of(0, 1));
  assert.deepEqual(Array.from(await p), [1]);
  assert.deepEqual(events, [[9, 8]]);
  // lost response: sent again with the next sequence number
  p = link.command(CMD.PING);
  await new Promise((r) => setTimeout(r, 50));
  respond(3, Uint8Array.of(0));
  await p;
  assert.equal(sent.length, 3);
  // error status
  p = link.command(CMD.PING);
  await new Promise((r) => setTimeout(r, 5));
  respond(4, Uint8Array.of(0xEA));  // -22
  await assert.rejects(p, /invalid argument/);
});

await test('status', () => {
  const p = concat(pack('BBIIhIBIBBIBIB', 1, 1, 433450000, 433450000, -90, 5000, 0,
    2308094, 1, 2, 91, 0, 0, 0), pack('hbbb', -95, -100, 3, 4));
  const st = parseStatus(p);
  assert.equal(st.rx, 433450000);
  assert.equal(st.squelch, -100);
  assert.equal(st.offset_uhf, 4);
  assert.equal(st.converter, 0);
  assert.equal(parseStatus(concat(p, pack('i', -1250000))).converter, -125000000);
});

await test('screen rle and bw', () => {
  const rle = concat(pack('BHHHB', 0, 4, 2, 1, 1), Uint8Array.of(3, 0x1F, 0, 1, 0xE0, 0x07));
  const s = decodeScreen(rle);
  assert.equal(s.rows[0].y, 1);
  assert.deepEqual(Array.from(s.rows[0].pixels), [0x1F, 0x1F, 0x1F, 0x07E0]);
  const bw = decodeScreen(concat(pack('BHHHB', 1, 8, 1, 0, 1), Uint8Array.of(0b101)));
  assert.deepEqual(Array.from(bw.rows[0].pixels), [1, 0, 1, 0, 0, 0, 0, 0]);
});

await test('csv', () => {
  const text = 'a,b\r\n1,"x, ""y"""\r\n';
  const rows = parseCsv(text);
  assert.deepEqual(rows, [['a', 'b'], ['1', 'x, "y"']]);
  assert.equal(toCsv(rows), text);
});

import { readFileSync } from 'node:fs';
import { parseIni, setLine } from '../js/settingsini.js';
const ini = readFileSync(new URL('./settings.ini', import.meta.url), 'utf8');

await test('a settings reload waits for the end of a transmission', async () => {
  let busy = 2;
  const command = async () => {
    if (busy-- > 0) throw Object.assign(new Error('busy'), { status: -16 });
    return 'done';
  };
  const run = (wait) => Link.prototype.configCommand.call({ command }, null, 1, wait, 1);
  assert.equal(await run(1000), 'done');
  busy = 1e9;
  await assert.rejects(run(5), /transmits or is saving/);
});

await test('settings.ini parse', () => {
  const s = parseIni(ini);
  assert.deepEqual(s.map((x) => x.name), ['ui', 'fm', 'vfo_a']);
  const b = s[0].items[0];
  assert.equal(b.name, 'brightness');
  assert.equal(b.kind, 'number');
  assert.deepEqual([b.min, b.max, b.step], [0, 100, 5]);
  assert.equal(b.where, 'Settings > Display > Brightness');
  const snd = s[1].items[0];
  assert.equal(snd.kind, 'choice');
  assert.deepEqual(snd.choices.map((c) => c.label), ['Off', 'Radio', 'Mic']);
  assert.match(snd.text, /48 kHz mono/);
  const call = s[1].items[2];
  assert.equal(call.value, 'OM1ABC ; x');
  assert.equal(call.kind, 'string');
  assert.deepEqual(s[0].items[1].choices.map((c) => c.label), ['Off', '5 s', '10 s', '15 s']);
});

await test('settings.ini set a line', () => {
  let t = setLine(ini, 'fm.usb_sound', '2');
  assert.match(t, /usb_sound = 2 ; 0\.\.2/);
  t = setLine(t, 'fm.callsign', 'A "B"');
  assert.match(t, /callsign = "A \\"B\\"" ; text/);
  t = setLine(t, 'scan.new_key', '1');
  assert.match(t, /\[scan\]\nnew_key = 1/);
  assert.throws(() => setLine(ini, 'nokey', '1'));
});

console.log(`${count} tests passed`);
