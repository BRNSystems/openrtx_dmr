// SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Places: distances, directions, locators, and the positions in APRS frames.
// APRS: "APRS Protocol Reference", version 1.0, chapters 5 to 10, 12 and 14
// (http://www.aprs.org/doc/APRS101.PDF); AX.25 addresses: AX.25 2.2, 3.12.

import { textOf } from './hostlink.js';

const RAD = Math.PI / 180;
const EARTH_KM = 6371;

/** {km, bearing} from a to b, both {lat, lon} in degrees. */
export function between(a, b) {
  const p1 = a.lat * RAD, p2 = b.lat * RAD, dl = (b.lon - a.lon) * RAD;
  const s = Math.sin((p2 - p1) / 2) ** 2 + Math.cos(p1) * Math.cos(p2) * Math.sin(dl / 2) ** 2;
  const y = Math.sin(dl) * Math.cos(p2);
  const x = Math.cos(p1) * Math.sin(p2) - Math.sin(p1) * Math.cos(p2) * Math.cos(dl);
  return { km: 2 * EARTH_KM * Math.asin(Math.min(1, Math.sqrt(s))),
    bearing: (Math.atan2(y, x) / RAD + 360) % 360 };
}

export const compass = (deg) =>
  ['N', 'NE', 'E', 'SE', 'S', 'SW', 'W', 'NW'][Math.round(deg / 45) % 8];
export const kmText = (km) => (km < 1 ? `${Math.round(km * 1000)} m` : `${Number(km.toFixed(km < 100 ? 1 : 0))} km`);
export const posText = (p) => `${p.lat.toFixed(5)} ${p.lon.toFixed(5)}`;

/** A place typed as "48.14 17.10" or as a locator, null for neither. */
export function parsePlace(text) {
  const t = text.trim();
  const n = /^(-?\d+(?:\.\d+)?)[\s,;]+(-?\d+(?:\.\d+)?)$/.exec(t);
  if (n) {
    const lat = Number(n[1]), lon = Number(n[2]);
    return Math.abs(lat) <= 90 && Math.abs(lon) <= 180 ? { lat, lon } : null;
  }
  const g = /^([A-R])([A-R])(\d)(\d)(?:([A-X])([A-X]))?$/i.exec(t);
  if (!g) return null;
  const v = (c) => c.toUpperCase().charCodeAt(0) - 65;
  const lon = v(g[1]) * 20 + Number(g[3]) * 2 - 180 + (g[5] ? (v(g[5]) + 0.5) / 12 : 1);
  const lat = v(g[2]) * 10 + Number(g[4]) - 90 + (g[6] ? (v(g[6]) + 0.5) / 24 : 0.5);
  return { lat, lon };
}

// -- APRS ----------------------------------------------------------------------------

const address = (b) => {
  let call = '';
  for (let i = 0; i < 6; i++) call += String.fromCharCode(b[i] >> 1);
  const ssid = (b[6] >> 1) & 15;
  return call.trim() + (ssid ? `-${ssid}` : '');
};

/** A UI frame: {source, destination, path, info: bytes}, or null. */
export function parseAx25(frame) {
  const calls = [];
  let at = 0;
  for (;;) {
    if (at + 7 > frame.length || calls.length > 10) return null;
    calls.push(address(frame.subarray(at, at + 7)));
    at += 7;
    if (frame[at - 1] & 1) break;
  }
  if (calls.length < 2 || frame[at] !== 0x03 || frame[at + 1] !== 0xF0) return null;
  return { destination: calls[0], source: calls[1], path: calls.slice(2), info: frame.subarray(at + 2) };
}

const degrees = (text, digits) => {
  const t = text.replace(/ /g, '5');    // Position ambiguity, chapter 6
  return Number(t.slice(0, digits)) + Number(t.slice(digits, digits + 5)) / 60;
};

/** Position at the start of a text, plain or compressed: {lat, lon, rest}. */
function position(t) {
  const p = /^(\d{2}[\d ]{2}\.[\d ]{2})([NS])(.)(\d{3}[\d ]{2}\.[\d ]{2})([EW])(.)/s.exec(t);
  if (p) {
    return { lat: degrees(p[1], 2) * (p[2] === 'S' ? -1 : 1),
      lon: degrees(p[4], 3) * (p[5] === 'W' ? -1 : 1), rest: t.slice(19) };
  }
  if (/^[/\\A-Za-j][!-{]{8}/.test(t) && t.length >= 13) {
    const base91 = (s) => [...s].reduce((n, c) => n * 91 + c.charCodeAt(0) - 33, 0);
    return { lat: 90 - base91(t.slice(1, 5)) / 380926, lon: base91(t.slice(5, 9)) / 190463 - 180,
      rest: t.slice(13) };
  }
  return null;
}

/** Mic-E, chapter 10: the latitude is in the destination address. */
function micE(destination, info) {
  const d = destination.split('-')[0].padEnd(6);
  let digits = '';
  for (const c of d) {
    if (c >= '0' && c <= '9') digits += c;
    else if (c >= 'A' && c <= 'J') digits += String.fromCharCode(c.charCodeAt(0) - 17);
    else if (c >= 'P' && c <= 'Y') digits += String.fromCharCode(c.charCodeAt(0) - 32);
    else if ('KLZ'.includes(c)) digits += '5';
    else return null;
  }
  if (info.length < 9) return null;
  const high = (i) => d[i] >= 'P';
  let deg = info[1] - 28 + (high(4) ? 100 : 0);
  if (deg >= 180 && deg <= 189) deg -= 80;
  else if (deg >= 190 && deg <= 199) deg -= 190;
  let min = info[2] - 28;
  if (min >= 60) min -= 60;
  const lon = deg + (min + (info[3] - 28) / 100) / 60;
  const lat = Number(digits.slice(0, 2)) + Number(`${digits.slice(2, 4)}.${digits.slice(4)}`) / 60;
  if (!(lat <= 90) || !(lon <= 180) || lon < 0) return null;
  return { lat: high(3) ? lat : -lat, lon: high(5) ? -lon : lon, rest: textOf(info.subarray(9)) };
}

/**
 * What an APRS frame says: {source, kind, position, comment}. An object or
 * item is a station with its own name, "by" being who sent it.
 */
export function parseAprs(frame) {
  const ax = parseAx25(frame);
  if (!ax || !ax.info.length) return null;
  const text = textOf(ax.info);
  const out = { source: ax.source, path: ax.path, kind: 'other', position: null, comment: text };
  const take = (p, kind) => {
    out.kind = kind;
    if (p) { out.position = { lat: p.lat, lon: p.lon }; out.comment = p.rest.trim(); }
  };
  switch (text[0]) {
    case '!': case '=': take(position(text.slice(1)), 'position'); break;
    case '/': case '@': take(position(text.slice(8)), 'position'); break;
    case '`': case "'": take(micE(ax.destination, ax.info), 'position'); break;
    case ';':
      if (text.length > 18) {
        out.by = ax.source;
        out.source = text.slice(1, 10).trim();
        take(position(text.slice(18)), 'object');
      }
      break;
    case ')': {
      const m = /^\)([^!_]{3,9})[!_]/.exec(text);
      if (m) {
        out.by = ax.source;
        out.source = m[1].trim();
        take(position(text.slice(m[0].length)), 'object');
      }
      break;
    }
    case ':': out.kind = 'message'; out.comment = `to ${text.slice(1, 10).trim()}: ${text.slice(11)}`; break;
    case '>': out.kind = 'status'; out.comment = text.slice(1); break;
    case 'T': out.kind = 'telemetry'; break;
    default: break;
  }
  return out;
}
