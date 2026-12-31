// SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Satellites: element files and passes. SGP4 of Spacetrack Report No. 3
// (Hoots and Roehrich, 1980), sections 6 and 12, as in openrtx/src/core/sgp4.c
// but in double precision; the look angles as in sat_pass.c. Near-Earth orbits
// only, under 225 minutes, as on the radio.

const PI2 = 2 * Math.PI, RAD = Math.PI / 180;
const KE = 0.0743669161, EARTH_KM = 6378.135;
const K2 = 0.5 * 1.082616e-3, K4 = 0.375 * 1.65597e-6, A30 = 0.253881e-5;
const DAY_MS = 86400000, EPOCH_MS = Date.UTC(2000, 0, 1);
const LINE = 69;
export const DEEP_SPACE_MINUTES = 225;
export const RADIO_SATELLITES = 24;   // SAT_LIST_MAX of core/sat_list.h

function checksumOk(line) {
  let sum = 0;
  for (const c of line.slice(0, LINE - 1)) sum += c === '-' ? 1 : (c >= '0' && c <= '9' ? Number(c) : 0);
  return line[LINE - 1] === String(sum % 10);
}

const exponent = (s) => Number(`${s[0] === '-' ? '-' : ''}0.${s.slice(1, 6).trim()}e${s.slice(6, 8).trim()}`);

/** The elements of two lines, null when they are damaged. */
export function parseElements(name, line1, line2) {
  if (line1.length < LINE || line2.length < LINE || line1[0] !== '1' || line2[0] !== '2' ||
      line1.slice(2, 7) !== line2.slice(2, 7) || !checksumOk(line1) || !checksumOk(line2)) return null;
  const n = (line, from, to) => Number(line.slice(from - 1, to));
  const year = n(line1, 19, 20);
  const e = {
    name: name || line1.slice(2, 7).trim(), line1, line2,
    epoch: Date.UTC(year + (year < 57 ? 2000 : 1900), 0, 1) + (n(line1, 21, 32) - 1) * DAY_MS,
    bstar: exponent(line1.slice(53, 61)), inclination: n(line2, 9, 16) * RAD,
    node: n(line2, 18, 25) * RAD, eccentricity: Number(`0.${line2.slice(26, 33).replace(/ /g, '0')}`),
    perigee: n(line2, 35, 42) * RAD, anomaly: n(line2, 44, 51) * RAD,
    motion: n(line2, 53, 63) * PI2 / 1440,
  };
  return Object.values(e).some((v) => typeof v === 'number' && !Number.isFinite(v)) || e.motion <= 0
    ? null : e;
}

/** {satellites, bad} of a file of two or three lines a satellite. */
export function parseTle(text) {
  const satellites = [];
  let title = '', first = null, bad = 0;
  for (const raw of text.split(/\r?\n/)) {
    const line = raw.trimEnd();
    if (line.length >= LINE && line.startsWith('1 ')) first = line;
    else if (line.length >= LINE && line.startsWith('2 ')) {
      const e = first && parseElements(title.replace(/^0 /, '').trim(), first, line);
      if (e) satellites.push(e); else bad++;
      title = ''; first = null;
    } else if (line && !line.startsWith('#')) { title = line; first = null; }
  }
  return { satellites, bad };
}

export const deepSpace = (e) => PI2 / e.motion >= DEEP_SPACE_MINUTES;
export const tleText = (list) => list.map((e) => `${e.name}\n${e.line1}\n${e.line2}\n`).join('');

/** A function giving {position, velocity} in km and km/s, minutes after the epoch. */
export function propagator(e) {
  const e0 = e.eccentricity, th = Math.cos(e.inclination), th2 = th * th, th4 = th2 * th2;
  const sinI = Math.sin(e.inclination), beta02 = 1 - e0 * e0;
  if (!(e0 >= 0 && e0 < 1)) throw new Error('no orbit');
  const k = 1.5 * K2 * (3 * th2 - 1) / (beta02 * Math.sqrt(beta02));
  const a1 = (KE / e.motion) ** (2 / 3), d1 = k / (a1 * a1);
  const a0 = a1 * (1 - d1 * (1 / 3 + d1 * (1 + 134 / 81 * d1))), d0 = k / (a0 * a0);
  const n0 = e.motion / (1 + d0), a = a0 / (1 - d0);
  if (PI2 / n0 >= DEEP_SPACE_MINUTES) throw new Error('deep space orbits are not supported');
  const perigeeKm = (a * (1 - e0) - 1) * EARTH_KM;
  if (perigeeKm < 0) throw new Error('no orbit');

  // Density: s from the centre in Earth radii, (q0 - s)^4
  const height = perigeeKm < 98 ? 20 : (perigeeKm < 156 ? perigeeKm - 78 : 78);
  const s = 1 + height / EARTH_KM, qs4 = ((120 - height) / EARTH_KM) ** 4;

  const p2 = (a * beta02) ** 2;
  const g1 = 1.5 * K2 / p2, g2 = 3 * K2 * K2 / (p2 * p2), g4 = 1.25 * K4 / (p2 * p2);
  const mRate = n0 * (1 + Math.sqrt(beta02) * (g1 * (3 * th2 - 1) + g2 * (13 - 78 * th2 + 137 * th4) / 16));
  const wRate = n0 * (-g1 * (1 - 5 * th2) + g2 * (7 - 114 * th2 + 395 * th4) / 16
    + g4 * (3 - 36 * th2 + 49 * th4));
  const oRate = n0 * th * (-2 * g1 + g2 * (4 - 19 * th2) / 2 + 2 * g4 * (3 - 7 * th2));

  const xi = 1 / (a - s), eta = a * e0 * xi, eta2 = eta * eta, psi2 = 1 - eta2;
  const coef = qs4 * xi ** 4, coef1 = coef / psi2 ** 3.5;
  const c2 = coef1 * n0 * (a * (1 + 1.5 * eta2 + e0 * eta * (4 + eta2))
    + 1.5 * K2 * xi / psi2 * (1.5 * th2 - 0.5) * (8 + 24 * eta2 + 3 * eta2 * eta2));
  const wave0 = 3 * (1 - 3 * th2) * (1 + 1.5 * eta2 - e0 * eta * (2 + 0.5 * eta2))
    + 0.75 * (1 - th2) * (2 * eta2 - e0 * eta * (1 + eta2)) * Math.cos(2 * e.perigee);
  const c4 = 2 * n0 * coef1 * a * beta02 * (eta * (2 + 0.5 * eta2) + e0 * (0.5 + 2 * eta2)
    - 2 * K2 * xi * wave0 / (a * psi2));
  const c1 = e.bstar * c2, c1sq = c1 * c1;
  const oDrag = -10.5 * n0 * K2 * th * c1 / (a * a * beta02);
  const axis = [c1, 0, 0, 0], lon = [1.5 * c1 * n0, 0, 0, 0];
  let eWave = 0, wDrag = 0, mDrag = 0;
  if (perigeeKm >= 220) {
    const d2 = 4 * a * xi * c1sq, d3 = d2 * xi * c1 * (17 * a + s) / 3;
    const d4 = d2 * xi * xi * c1sq * (221 * a + 31 * s) / 6;
    axis.splice(1, 3, d2, d3, d4);
    lon.splice(1, 3, n0 * (d2 + 2 * c1sq), n0 * 0.25 * (3 * d3 + c1 * (12 * d2 + 10 * c1sq)),
      n0 * 0.2 * (3 * d4 + 12 * c1 * d3 + 6 * d2 * d2 + 15 * c1sq * (2 * d2 + c1sq)));
    eWave = e.bstar * 2 * coef1 * a * beta02 * (1 + 2.75 * (eta2 + eta * e0) + e0 * eta * eta2);
    if (e0 > 1e-4) {
      wDrag = e.bstar * (coef * xi * A30 * n0 * sinI / (K2 * e0)) * Math.cos(e.perigee);
      mDrag = -(2 / 3) * coef * e.bstar / (e0 * eta);
    }
  }
  const mStart = (1 + eta * Math.cos(e.anomaly)) ** 3, sinM0 = Math.sin(e.anomaly);
  const poly = (c, t) => t * (c[0] + t * (c[1] + t * (c[2] + t * c[3])));

  return (t) => {
    const mdf = e.anomaly + mRate * t;
    const drag = wDrag * t + mDrag * ((1 + eta * Math.cos(mdf)) ** 3 - mStart);
    const mp = mdf + drag, w = e.perigee + wRate * t - drag;
    const node = e.node + t * (oRate + oDrag * t);
    const ecc = e0 - e.bstar * c4 * t - eWave * (Math.sin(mp) - sinM0);
    const shrink = 1 - poly(axis, t), ax = a * shrink * shrink;
    if (shrink <= 0 || ecc >= 1 || ecc < -0.001 || ax < 0.95) throw new Error('it has come down');

    // Long periods
    const beta2 = 1 - ecc * ecc, n = KE / ax ** 1.5, axn = ecc * Math.cos(w);
    const lp = A30 / (4 * K2) * sinI / (ax * beta2);
    const ayn = ecc * Math.sin(w) + lp;
    const u = (mp + w + t * poly(lon, t)
      + 0.5 * lp * axn * (3 + 5 * th) / Math.max(1 + th, 1e-6)) % PI2;
    let x = u;
    for (let i = 0; i < 10; i++) {
      const step = (u - ayn * Math.cos(x) + axn * Math.sin(x) - x)
        / (1 - ayn * Math.sin(x) - axn * Math.cos(x));
      x += step;
      if (Math.abs(step) < 1e-10) break;
    }

    // Short periods
    const sinX = Math.sin(x), cosX = Math.cos(x);
    const esinE = axn * sinX - ayn * cosX, el2 = axn * axn + ayn * ayn, pl = ax * (1 - el2);
    if (pl <= 0) throw new Error('it has come down');
    const r = ax * (1 - axn * cosX - ayn * sinX);
    const rdot = KE * Math.sqrt(ax) * esinE / r, rfdot = KE * Math.sqrt(pl) / r;
    const betaL = Math.sqrt(1 - el2), part = esinE / (1 + betaL);
    const cosU = ax / r * (cosX - axn + ayn * part), sinU = ax / r * (sinX - ayn - axn * part);
    const sin2u = 2 * sinU * cosU, cos2u = 2 * cosU * cosU - 1;
    const kp = K2 / pl, kp2 = kp / pl;
    const rk = r * (1 - 1.5 * kp2 * betaL * (3 * th2 - 1)) + 0.5 * kp * (1 - th2) * cos2u;
    const uk = Math.atan2(sinU, cosU) - 0.25 * kp2 * (7 * th2 - 1) * sin2u;
    const nk = node + 1.5 * kp2 * th * sin2u;
    const ik = e.inclination + 1.5 * kp2 * th * sinI * cos2u;
    const rdk = rdot - kp * n * (1 - th2) * sin2u;
    const rfk = rfdot + kp * n * ((1 - th2) * cos2u - 1.5 * (1 - 3 * th2));
    const mv = [-Math.sin(nk) * Math.cos(ik), Math.cos(nk) * Math.cos(ik), Math.sin(ik)];
    const nv = [Math.cos(nk), Math.sin(nk), 0];
    const uv = mv.map((m, i) => m * Math.sin(uk) + nv[i] * Math.cos(uk));
    const vv = mv.map((m, i) => m * Math.cos(uk) - nv[i] * Math.sin(uk));
    return { position: uv.map((v) => rk * v * EARTH_KM),
      velocity: uv.map((v, i) => (rdk * v + rfk * vv[i]) * EARTH_KM / 60) };
  };
}

/** A function giving {azimuth, elevation, range, rate} at a time in ms. */
export function tracker(elements, place) {
  const orbit = propagator(elements);
  const lat = place.lat * RAD, lon = place.lon * RAD;
  // WGS84
  const n = 6378.137 / Math.sqrt(1 - 0.00669438 * Math.sin(lat) ** 2), up = (place.alt || 0) / 1000;
  const here = [(n + up) * Math.cos(lat) * Math.cos(lon), (n + up) * Math.cos(lat) * Math.sin(lon),
    (n * (1 - 0.00669438) + up) * Math.sin(lat)];
  return (time) => {
    const { position: p, velocity: v } = orbit((time - elements.epoch) / 60000);
    // Sidereal time: Meeus, Astronomical Algorithms, 12.4
    const days = (time - EPOCH_MS) / DAY_MS - 0.5;
    const theta = (280.46061837 + 360.98564736629 * days) % 360 * RAD;
    const c = Math.cos(theta), s = Math.sin(theta), spin = 7.292115e-5;
    const x = c * p[0] + s * p[1], y = c * p[1] - s * p[0];
    const vx = c * v[0] + s * v[1] + spin * y, vy = c * v[1] - s * v[0] - spin * x;
    const d = [x - here[0], y - here[1], p[2] - here[2]];
    const range = Math.hypot(...d);
    const out = Math.cos(lon) * d[0] + Math.sin(lon) * d[1];
    const east = Math.cos(lon) * d[1] - Math.sin(lon) * d[0];
    const north = Math.cos(lat) * d[2] - Math.sin(lat) * out;
    const high = Math.cos(lat) * out + Math.sin(lat) * d[2];
    return { azimuth: (Math.atan2(east, north) / RAD + 360) % 360,
      elevation: Math.atan2(high, Math.hypot(east, north)) / RAD, range,
      rate: (d[0] * vx + d[1] * vy + d[2] * v[2]) / range };
  };
}

/** Passes between two times in ms: [{start, peak, end, startAz, peakAz, endAz, elevation}]. */
export function passes(elements, place, from, until) {
  const look = tracker(elements, place);
  const elevation = (t) => { try { return look(t).elevation; } catch (e) { return -90; } };
  const crossing = (below, above) => {
    let a = below, b = above;
    while (Math.abs(b - a) > 500) {
      const m = (a + b) / 2;
      if (elevation(m) >= 0) b = m; else a = m;
    }
    return b;
  };
  const out = [];
  let before = from, was = elevation(from), rise = null;
  if (was >= 0) {
    let back = from;
    while (from - back < 4 * 3600000 && elevation(back) >= 0) back -= 60000;
    rise = crossing(back, back + 60000);
  }
  while (before < until || rise !== null) {
    const t = before + (was < -20 ? 180000 : 60000), now = elevation(t);
    if (rise === null && now >= 0) rise = crossing(before, t);
    else if (rise !== null && (now < 0 || t - rise > 8 * 3600000)) {
      const end = now < 0 ? crossing(t, before) : t;
      let low = rise, high = end;
      while (high - low > 1000) {
        const third = (high - low) / 3;
        if (elevation(low + third) < elevation(high - third)) low += third; else high -= third;
      }
      const peak = (low + high) / 2;
      out.push({ elements, start: rise, peak, end, elevation: elevation(peak),
        startAz: look(rise).azimuth, peakAz: look(peak).azimuth, endAz: look(end).azimuth });
      rise = null;
    }
    before = t; was = now;
  }
  return out;
}
