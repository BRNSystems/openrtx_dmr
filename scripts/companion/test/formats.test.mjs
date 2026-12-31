// SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// node scripts/companion/test/formats.test.mjs
// Messages, inbox, APRS, pictures, archives, user database, satellites.
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { bytesOf, textOf, concat, pack, crc16, transmits, CMD, Link, slipEncode, buildFrame,
  parseLogRecords, parseSweep } from '../js/hostlink.js';
import { KINDS, RECEIVED, buildMessage, messageProblem, plainText, parseInbox, parseContacts, parseQuick,
  peerOf, contactName } from '../js/messages.js';
import { parseAprs, between, parsePlace } from '../js/places.js';
import { bmpBytes, parseBmp, sstvName, tarPieces, parseTar, parseUsers, buildUserdb } from '../js/formats.js';
import { parseElements, parseTle, propagator, passes, deepSpace } from '../js/satellites.js';

const hex = (b) => Buffer.from(b).toString('hex');
let count = 0;
const test = async (name, fn) => { await fn(); count++; console.log('ok', name); };
const kind = (id) => KINDS.find((k) => k.id === id);
const near = (a, b, d) => assert.ok(Math.abs(a - b) <= d, `${a} is not ${b}`);

await test('message payloads, as rtxctl sends them', () => {
  assert.equal(hex(buildMessage(kind(1), '1234', 'cq de n0call')), '01d2040000' + hex(bytesOf('CQ DE N0CALL')));
  assert.equal(hex(buildMessage(kind(3), 'n0call-7', 'Hi 73')), '0300000000' + hex(bytesOf('N0CALL-7\0Hi 73')));
  assert.equal(hex(buildMessage(kind(13), '16777215', 'Hi')), '0dffffff00' + hex(bytesOf('Hi')));
  assert.equal(hex(buildMessage(kind(8), 'all', 'Hi')), '0800000000' + hex(bytesOf('ALL\0Hi')));
  assert.equal(hex(buildMessage(kind(15), '', '12345')), '0f00000000' + hex(bytesOf('12345')));
});

await test('limits of each kind', () => {
  for (const k of KINDS) {
    const to = { m17: 'N0CALL', aprs: 'N0CALL' }[k.to] || '1';
    if (k.id === 15) continue;
    assert.equal(messageProblem(k, to, '1'.repeat(k.max)), null, k.name);
    assert.match(messageProblem(k, to, '1'.repeat(k.max + 1)), /characters/, k.name);
    assert.ok(messageProblem(k, to, ' '), k.name);
  }
  assert.ok(messageProblem(kind(15), '', '1234'));
  assert.ok(messageProblem(kind(7), '', '12E'));
  assert.ok(messageProblem(kind(4), '0', 'x'));
  assert.ok(messageProblem(kind(4), '16777216', 'x'));
  assert.ok(messageProblem(kind(2), '2097152', 'x'));
  assert.ok(messageProblem(kind(3), 'N0CALL<', 'x'));
  assert.ok(messageProblem(kind(8), 'N0CALL\0x', 'x'));
  assert.equal(plainText('P\u0159\u00edli\u0161\nok \u20ac', kind(4)), 'Prilis ok ?');
});

await test('the page knows the kinds and limits of rtxctl', () => {
  const py = JSON.parse(execFileSync('python3', ['-c', `
import sys, json; sys.path.insert(0, sys.argv[1]); import rtxctl as r
print(json.dumps({"kinds": sorted(r.TRANSPORTS), "mesh": r.MESH_TEXT_MAX,
  "cmd": {k[4:]: v for k, v in vars(r).items() if k.startswith("CMD_")}, "modes": r.MODES}))`,
  new URL('../..', import.meta.url).pathname], { encoding: 'utf8' }));
  assert.deepEqual([...KINDS, ...RECEIVED].map((k) => k.id).sort((a, b) => a - b), py.kinds);
  assert.equal(kind(13).max, py.mesh);
  for (const [name, value] of Object.entries(CMD)) {
    const there = Object.entries(py.cmd).find(([, v]) => v === value);
    assert.ok(there, `${name} is not a command of rtxctl`);
  }
});

function record(fields) {
  const r = new Uint8Array(112);
  r.set(pack('IIII', 0x48534D52, fields.sequence, fields.source || 0, fields.destination || 0));
  const text = bytesOf(fields.text);
  r[18] = fields.transport; r[19] = text.length;
  r.set(text, 20);
  r.set(bytesOf(fields.sourceCall || ''), 88);
  r.set(bytesOf(fields.destinationCall || ''), 98);
  r[108] = fields.flags || 0;
  const minutes = fields.minutes || 0;
  r.set([minutes & 255, (minutes >> 8) & 255, minutes >> 16], 109);
  r.set(pack('H', crc16(r)), 16);
  return r;
}

await test('inbox', () => {
  const sector = new Uint8Array(4096).fill(0xFF);
  sector.set(record({ sequence: 7, source: 2300001, destination: 5, transport: 4, text: 'Hi', minutes: 1440 }), 0);
  sector.set(record({ sequence: 8, transport: 8, text: 'Yo', destinationCall: 'N0CALL', flags: 1 }), 112);
  sector.set(record({ sequence: 9, transport: 8, text: 'broken' }), 224);
  sector[224 + 22] ^= 1;
  sector[36 * 112 + 1] = 0;
  const m = parseInbox(sector);
  assert.equal(m.length, 2);
  assert.deepEqual([m[0].text, m[0].time.toISOString(), peerOf(m[0])],
    ['Hi', '2020-01-02T00:00:00.000Z', '2300001']);
  assert.deepEqual([m[1].delivery, peerOf(m[1]), m[1].time], ['confirmed', 'N0CALL', null]);
  assert.equal(parseInbox(sector.subarray(0, 112)).length, 1);   // A file cut short
});

await test('contacts and quick texts', () => {
  const c = parseContacts('name,mode,address,key\nJoe,m17,N0CALL,\nAnn,DMR,2300001,secret\nX,none,1,\n');
  assert.deepEqual(c.map((x) => [x.name, x.kind.id]), [['Joe', 8], ['Ann', 4]]);
  assert.equal(contactName(c, 8, 'n0call'), 'Joe');
  assert.equal(contactName(c, 10, '2300001'), 'Ann');
  assert.deepEqual(parseQuick('# x\nHello\n\n Bye \n'), ['Hello', 'Bye']);
});

await test('what transmits needs leave, and is sent once', async () => {
  assert.ok(transmits(CMD.SEND_SMS, buildMessage(kind(4), '1', 'x')));
  assert.ok(transmits(CMD.PTT, Uint8Array.of(1)) && !transmits(CMD.PTT, Uint8Array.of(0)));
  assert.ok(transmits(CMD.XFER, Uint8Array.of(0)) && transmits(CMD.XFER, Uint8Array.of(5)));
  assert.ok(!transmits(CMD.XFER, Uint8Array.of(1)) && !transmits(CMD.KISS, Uint8Array.of(0)));
  assert.ok(transmits(CMD.M17, Uint8Array.of(1, 2)) && !transmits(CMD.M17, Uint8Array.of(1, 1)));
  assert.ok(transmits(CMD.M17, Uint8Array.of(3, 0, 1)) && transmits(CMD.M17, Uint8Array.of(3, 0, 2)));
  assert.ok(!transmits(CMD.M17, Uint8Array.of(3, 0, 0)));
  const sent = [];
  const t = { write: async (d) => { sent.push(d); }, close: async () => {} };
  const link = new Link(t, { timeoutMs: 10 });
  await assert.rejects(link.sendMessage(buildMessage(kind(4), '1', 'x')), /not allowed/);
  await assert.rejects(link.ptt(true), /not allowed/);
  await assert.rejects(link.sstvSend('/x.bmp'), /not allowed/);
  assert.equal(sent.length, 0);
  link.txAllowed = () => true;
  const p = link.sendMessage(buildMessage(kind(4), '1', 'x'));
  await new Promise((r) => setTimeout(r, 60));
  assert.equal(sent.length, 1);
  link.txAllowed = () => false;
  const late = assert.rejects(link.sendMessage(buildMessage(kind(4), '1', 'y')), /not allowed/);
  t.onData(slipEncode(buildFrame(CMD.SEND_SMS | 0x80, 1, Uint8Array.of(0))));
  await p; await late;          // Turned off while it waited: not sent
  assert.equal(sent.length, 1);
});

await test('log records: converter bit; sweep across bands', () => {
  const rec = pack('IIH', 0, 0x80000000 + 145500000, 12);
  const [r] = parseLogRecords(concat(Uint8Array.of(1), rec, new Uint8Array(32 - rec.length)));
  assert.equal(r.freq, 145500000);
  assert.equal(r.converter, true);
  const sweep = parseSweep(concat(pack('IIIB', 7, 173975000, 25000, 3),
    Uint8Array.of(0x9C, 0x80, 0xA0), pack('BBi', 1, 0, 226000000)));
  assert.deepEqual(sweep.freqs, [173975000, 400000000, 400025000]);
  assert.deepEqual(sweep.levels, [-100, null, -96]);
});

function ax25(source, destination, info) {
  const call = (c, last) => {
    const [name, ssid = '0'] = c.split('-');
    return [...name.padEnd(6)].map((x) => x.charCodeAt(0) << 1).concat(0x60 | (Number(ssid) << 1) | last);
  };
  return Uint8Array.from([...call(destination, 0), ...call(source, 1), 3, 0xF0, ...bytesOf(info)]);
}

await test('APRS positions', () => {
  // The examples of APRS101.PDF, chapters 8 and 9
  let a = parseAprs(ax25('N0CALL-9', 'APRS', '!4903.50N/07201.75W-Test 001234'));
  assert.equal(a.source, 'N0CALL-9');
  near(a.position.lat, 49.05833, 1e-4); near(a.position.lon, -72.02917, 1e-4);
  assert.equal(a.comment, 'Test 001234');
  a = parseAprs(ax25('N0CALL', 'APRS', '=/5L!!<*e7> sTComment'));
  near(a.position.lat, 49.5, 1e-4); near(a.position.lon, -72.75, 1e-4);
  a = parseAprs(ax25('N0CALL', 'APRS', ';LEADER   *092345z4903.50N/07201.75W>'));
  assert.deepEqual([a.source, a.by, a.kind], ['LEADER', 'N0CALL', 'object']);
  // Mic-E, chapter 10: 33 25.64 N in the destination S32U6T, 12 07.74 W in
  // the info; V in place of 6 adds 100 degrees
  a = parseAprs(ax25('N0CALL', 'S32U6T', '`(_f n"Oj/'));
  near(a.position.lon, -12.129, 1e-4);
  a = parseAprs(ax25('N0CALL', 'S32UVT', '`(_f n"Oj/'));
  near(a.position.lat, 33.42733, 1e-4); near(a.position.lon, -112.129, 1e-4);
  a = parseAprs(ax25('N0CALL', 'APRS', ':N1CALL   :Hello{1'));
  assert.deepEqual([a.kind, a.comment], ['message', 'to N1CALL: Hello{1']);
  assert.equal(parseAprs(Uint8Array.of(1, 2, 3)), null);
  assert.equal(parseAprs(ax25('N0CALL', 'APRS', '!garbage')).position, null);
});

await test('places', () => {
  assert.deepEqual(parsePlace('50.5, 14.25'), { lat: 50.5, lon: 14.25 });
  const p = parsePlace('JO70FC');
  near(p.lat, 50.104, 0.01); near(p.lon, 14.458, 0.01);
  assert.equal(parsePlace('100 0'), null);
  const d = between({ lat: 0, lon: 0 }, { lat: 0, lon: 1 });
  near(d.km, 111.19, 0.02); near(d.bearing, 90, 1e-6);
});

await test('bitmaps', () => {
  const rgba = Uint8ClampedArray.from([255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 9, 8, 7, 255, 0, 0, 0, 255, 255, 255, 255, 255]);
  const b = bmpBytes(rgba, 3, 2);
  assert.equal(b.length, 54 + 12 * 2);
  assert.deepEqual(parseBmp(b), { width: 3, height: 2, data: rgba });
  assert.throws(() => parseBmp(new Uint8Array(100)));
  assert.deepEqual(sstvName('00012_20261231-0102_MartinM1.bmp') && sstvName('00012_MartinM1.bmp').number, 12);
});

await test('archives', () => {
  const files = [{ name: 'files/settings.ini', data: bytesOf('a=1\n') },
    { name: 'x'.repeat(90) + '/' + 'y'.repeat(60), data: new Uint8Array(513).fill(7) },
    { name: 'empty', data: new Uint8Array(0) }];
  const tar = concat(...tarPieces(files, 0));
  assert.equal(tar.length % 512, 0);
  assert.deepEqual(parseTar(tar).map((f) => [f.name, hex(f.data)]), files.map((f) => [f.name, hex(f.data)]));
  // Another program reads it
  const names = execFileSync('python3', ['-c',
    'import sys,tarfile,io;print("\\n".join(tarfile.open(fileobj=io.BytesIO(sys.stdin.buffer.read())).getnames()))'],
  { input: Buffer.from(tar), encoding: 'utf8' });
  assert.deepEqual(names.trim().split('\n'), files.map((f) => f.name));
  assert.throws(() => parseTar(tar.subarray(0, 514)));
});

await test('user database, byte for byte as rtxctl makes it', () => {
  const users = parseUsers('RADIO_ID,CALLSIGN,FIRST_NAME\n2300002,N1CALL,Ji\u0159\u00ed\n2300001,N0CALL,Ann\n1,OTHER,X\n', ['23']);
  assert.deepEqual(users, [[2300001, 'N0CALL', 'Ann'], [2300002, 'N1CALL', 'Ji\u0159\u00ed']]);
  const py = execFileSync('python3', ['-c', `
import sys; sys.path.insert(0, sys.argv[1]); import rtxctl as r
sys.stdout.buffer.write(r.userdb_build([(2300001, "N0CALL", "Ann"), (2300002, "N1CALL", "Ji\\u0159\\u00ed")]))`,
  new URL('../..', import.meta.url).pathname]);
  assert.equal(hex(buildUserdb(users)), hex(py));
  assert.throws(() => parseUsers('a,b\n1,2\n'), /RADIO_ID/);
});

const complete = (l) => {
  const line = l.padEnd(68);
  return line + [...line].reduce((n, c) => n + (c === '-' ? 1 : (/\d/.test(c) ? Number(c) : 0)), 0) % 10;
};

await test('SGP4: Spacetrack Report No. 3, section 13', () => {
  const e = parseElements('', complete('1 88888U          80275.98708465  .00073094  13844-3  66816-4 0    8'),
    complete('2 88888  72.8435 115.9689 0086731  52.6988 110.5714 16.05824518  105'));
  const at = propagator(e);
  for (const [t, p, v] of [
    [0, [2328.97048951, -5995.22076416, 1719.97067261], [2.91207230, -0.98341546, -7.09081703]],
    [720, [2567.56195068, -6112.50384522, 713.96397400], [2.44024599, 0.09810869, -7.31995916]],
    [1440, [2742.55133057, -6079.67144775, -326.38095856], [1.94850229, 1.21106251, -7.35619372]]]) {
    const got = at(t);
    p.forEach((x, i) => near(got.position[i], x, 0.02));
    v.forEach((x, i) => near(got.velocity[i], x, 1e-4));
  }
});

await test('passes, those of tests/unit/satellites.cpp', () => {
  const l1 = complete('1 25544U 98067A   26364.51782528  .00016717  00000-0  30375-3 0  999');
  const l2 = complete('2 25544  51.6416 247.4627 0006703 130.5360 325.0288 15.49815308    0');
  const { satellites, bad } = parseTle(`0 ISS (ZARYA)\r\n${l1}\r\n${l2}\r\n${l1}\n${l2.slice(0, 68)}x\n`);
  assert.deepEqual([satellites.length, bad, satellites[0].name], [1, 1, 'ISS (ZARYA)']);
  assert.ok(!deepSpace(satellites[0]));
  const day = Date.UTC(2026, 11, 31), base = Date.UTC(2000, 0, 1) / 1000;
  const found = passes(satellites[0], { lat: 50, lon: 14.5, alt: 300 }, day, day + 86400000);
  const want = [[852025889, 852026050, 852026212, 157, 3, 97], [852031491, 852031795, 852032101, 214, 24, 74],
    [852037258, 852037583, 852037910, 251, 87, 74], [852043071, 852043397, 852043722, 276, 64, 89],
    [852048881, 852049206, 852049529, 287, 66, 118], [852054697, 852054983, 852055268, 283, 16, 159]];
  assert.equal(found.length, want.length);
  found.forEach((p, i) => {
    near(p.start / 1000 - base, want[i][0], 2); near(p.end / 1000 - base, want[i][2], 2);
    near(p.startAz, want[i][3], 1.5); near(p.elevation, want[i][4], 1); near(p.endAz, want[i][5], 1.5);
  });
});

console.log(`${count} tests passed`);
