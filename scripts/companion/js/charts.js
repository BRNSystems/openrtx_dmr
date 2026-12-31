// SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Charts on a canvas: lines over time, a polar plot of places. The colours are
// the variables of style.css, read as they are drawn, so both themes work.
// Every chart has a hover text; the views show the same values as a table.

import { h } from './ui.js';
import { compass, kmText } from './places.js';

const css = (name) => getComputedStyle(document.documentElement).getPropertyValue(name).trim();

/** The context of a canvas as wide as its box, in CSS pixels, cleared. */
function prepare(canvas, height) {
  const width = Math.max(200, canvas.clientWidth || canvas.parentElement?.clientWidth || 600);
  const scale = window.devicePixelRatio || 1;
  if (canvas.width !== Math.round(width * scale) || canvas.height !== Math.round(height * scale)) {
    canvas.width = Math.round(width * scale);
    canvas.height = Math.round(height * scale);
  }
  const ctx = canvas.getContext('2d');
  ctx.setTransform(scale, 0, 0, scale, 0, 0);
  ctx.clearRect(0, 0, width, height);
  ctx.font = '12px system-ui, sans-serif';
  ctx.lineJoin = ctx.lineCap = 'round';
  return { ctx, width, height };
}

/** Clean ticks between two values. */
export function ticks(min, max, about = 5) {
  const raw = (max - min) / about || 1, power = 10 ** Math.floor(Math.log10(raw));
  const step = [1, 2, 5, 10].map((m) => m * power).find((s) => s >= raw);
  const out = [];
  for (let v = Math.ceil(min / step) * step; v <= max + step / 1e6; v += step) out.push(Number(v.toFixed(6)));
  return out;
}

const PAD = { left: 48, right: 14, top: 10, bottom: 24 };

/**
 * Lines on one pair of axes. set({x: [], series: [{name, values, color}],
 * bars}): values may hold null for a gap; color is a CSS variable. Options:
 * height, yMin, yMax (the least the axis shows), xText(v), yText(v).
 */
export function lineChart(options) {
  const { height = 220, yMin, yMax, xText = String, yText = String, label = 'Chart' } = options;
  const canvas = h('canvas', { class: 'chart', role: 'img', 'aria-label': label });
  const tip = h('div', { class: 'tip', hidden: true });
  const legend = h('div', { class: 'legend' });
  const box = h('div', { class: 'chart-box' }, legend, canvas, tip);
  canvas.style.height = `${height}px`;
  let data = { x: [], series: [] }, hover = null;

  function scales(width) {
    const all = data.series.flatMap((s) => s.values).filter((v) => v !== null && v !== undefined);
    const lo = Math.min(yMin ?? Infinity, ...all), hi = Math.max(yMax ?? -Infinity, ...all);
    const y0 = Number.isFinite(lo) ? lo : 0, y1 = Number.isFinite(hi) && hi > y0 ? hi : y0 + 1;
    const x0 = data.x[0] ?? 0, x1 = data.x.length > 1 ? data.x[data.x.length - 1] : x0 + 1;
    return { x0, x1, y0, y1,
      px: (v) => PAD.left + (v - x0) / (x1 - x0 || 1) * (width - PAD.left - PAD.right),
      py: (v) => height - PAD.bottom - (v - y0) / (y1 - y0) * (height - PAD.top - PAD.bottom) };
  }

  function draw() {
    const { ctx, width } = prepare(canvas, height);
    const s = scales(width);
    ctx.lineWidth = 1;
    ctx.strokeStyle = css('--grid');
    ctx.fillStyle = css('--muted');
    ctx.textBaseline = 'middle';
    ctx.textAlign = 'right';
    for (const v of ticks(s.y0, s.y1)) {
      const y = Math.round(s.py(v)) + 0.5;
      ctx.beginPath(); ctx.moveTo(PAD.left, y); ctx.lineTo(width - PAD.right, y); ctx.stroke();
      ctx.fillText(yText(v), PAD.left - 6, y);
    }
    ctx.textBaseline = 'alphabetic';
    const n = width < 480 ? 2 : 4;
    for (let i = 0; data.x.length > 1 && i <= n; i++) {
      ctx.textAlign = i === 0 ? 'left' : (i === n ? 'right' : 'center');
      const v = s.x0 + (s.x1 - s.x0) * i / n;
      ctx.fillText(xText(v), s.px(v), height - 6);
    }
    for (const line of data.series) {
      ctx.strokeStyle = css(line.color || '--series-1');
      ctx.lineWidth = 2;
      ctx.beginPath();
      let pen = false;
      line.values.forEach((v, i) => {
        if (v === null || v === undefined) { pen = false; return; }
        const x = s.px(data.x[i]), y = s.py(v);
        if (pen) ctx.lineTo(x, y); else ctx.moveTo(x, y);
        pen = true;
      });
      ctx.stroke();
    }
    if (hover === null || !data.x.length) { tip.hidden = true; return; }
    hover = Math.min(hover, data.x.length - 1);
    const x = s.px(data.x[hover]);
    ctx.strokeStyle = css('--muted');
    ctx.lineWidth = 1;
    ctx.beginPath(); ctx.moveTo(x, PAD.top); ctx.lineTo(x, height - PAD.bottom); ctx.stroke();
    for (const line of data.series) {
      const v = line.values[hover];
      if (v === null || v === undefined) continue;
      ctx.beginPath(); ctx.arc(x, s.py(v), 4, 0, 2 * Math.PI);
      ctx.fillStyle = css(line.color || '--series-1'); ctx.fill();
      ctx.lineWidth = 2; ctx.strokeStyle = css('--panel'); ctx.stroke();
    }
    tip.replaceChildren(...data.series.map((l) => h('div', {},
      h('strong', {}, l.values[hover] === null ? '-' : yText(l.values[hover])),
      data.series.length > 1 ? ` ${l.name}` : '')), h('div', { class: 'muted' }, xText(data.x[hover])));
    tip.hidden = false;
    tip.style.left = `${Math.min(width - tip.offsetWidth - 4, Math.max(0, x + 10))}px`;
    tip.style.top = `${PAD.top + legend.offsetHeight}px`;
  }

  const at = (e) => {
    if (!data.x.length) return;
    const box2 = canvas.getBoundingClientRect(), s = scales(box2.width);
    const v = s.x0 + (e.clientX - box2.left - PAD.left) / (box2.width - PAD.left - PAD.right) * (s.x1 - s.x0);
    hover = data.x.reduce((best, x, i) => (Math.abs(x - v) < Math.abs(data.x[best] - v) ? i : best), 0);
    draw();
  };
  canvas.addEventListener('pointermove', at);
  canvas.addEventListener('pointerdown', at);
  canvas.addEventListener('pointerleave', () => { hover = null; draw(); });
  new ResizeObserver(() => draw()).observe(canvas);

  return { box, draw,
    set(next) {
      data = next;
      legend.replaceChildren(...(data.series.length > 1 ? data.series.map((s) =>
        h('span', {}, h('i', { class: `key ${(s.color || '--series-1').slice(2)}` }), s.name)) : []));
      draw();
    } };
}

/**
 * Places around a centre, north up, the distance on a square root scale so
 * near and far are both seen. set(centre, [{name, position, kind, text}]);
 * kinds: [{name, color, shape}] by the kind of a place.
 */
export function polarPlot({ kinds, label = 'Places by direction and distance', onPick }) {
  const canvas = h('canvas', { class: 'chart polar', role: 'img', 'aria-label': label });
  const tip = h('div', { class: 'tip', hidden: true });
  const box = h('div', { class: 'chart-box polar' },
    h('div', { class: 'legend' }, kinds.map((k) =>
      h('span', {}, h('i', { class: `dot ${k.shape} ${k.color.slice(2)}` }), k.name))), canvas, tip);
  let places = [], hits = [], hover = null;

  function draw() {
    const size = Math.min(520, box.clientWidth || 400);
    canvas.style.width = canvas.style.height = `${size}px`;
    const { ctx, width } = prepare(canvas, size);
    const c = width / 2, R = c - 22;
    const far = Math.max(1, ...places.map((p) => p.km));
    const max = [1, 2, 5, 10, 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20040].find((m) => m >= far) || far;
    const radius = (km) => Math.sqrt(km / max) * R;
    ctx.lineWidth = 1;
    ctx.strokeStyle = css('--grid');
    ctx.fillStyle = css('--muted');
    ctx.textAlign = 'center';
    ctx.textBaseline = 'middle';
    for (const f of [0.04, 0.25, 1]) {
      ctx.beginPath(); ctx.arc(c, c, Math.sqrt(f) * R, 0, 2 * Math.PI); ctx.stroke();
    }
    for (let a = 0; a < 360; a += 45) {
      const s = Math.sin(a * Math.PI / 180), k = -Math.cos(a * Math.PI / 180);
      ctx.beginPath(); ctx.moveTo(c, c); ctx.lineTo(c + s * R, c + k * R); ctx.stroke();
      ctx.fillText(compass(a), c + s * (R + 12), c + k * (R + 12));
    }
    ctx.textAlign = 'left';
    const taken = [];
    for (const f of [0.04, 0.25, 1]) {
      const x = c + 4, y = c - Math.sqrt(f) * R + 9, text = kmText(max * f);
      ctx.fillText(text, x, y);
      taken.push([x, y - 7, x + ctx.measureText(text).width, y + 7]);
    }
    hits = places.map((p) => {
      const a = p.bearing * Math.PI / 180, r = radius(p.km);
      return { p, x: c + Math.sin(a) * r, y: c - Math.cos(a) * r };
    });
    for (const { p, x, y } of hits) {
      const k = kinds[p.kind];
      ctx.beginPath();
      if (k.shape === 'square') ctx.rect(x - 4.5, y - 4.5, 9, 9);
      else if (k.shape === 'diamond') { ctx.moveTo(x, y - 6); ctx.lineTo(x + 6, y); ctx.lineTo(x, y + 6); ctx.lineTo(x - 6, y); ctx.closePath(); }
      else ctx.arc(x, y, 5, 0, 2 * Math.PI);
      ctx.fillStyle = css(k.color); ctx.fill();
      ctx.lineWidth = 2; ctx.strokeStyle = css('--panel'); ctx.stroke();
      // A name only where it covers no other; the rest are in the hover and the table
      const w = ctx.measureText(p.name).width, left = x + 9 + w > width ? x - 9 - w : x + 9;
      const spot = [left, y - 7, left + w, y + 7];
      const clash = taken.some((t) => spot[0] < t[2] && spot[2] > t[0] && spot[1] < t[3] && spot[3] > t[1])
        || hits.some((o) => o.p !== p && o.x > spot[0] - 6 && o.x < spot[2] + 6 && o.y > spot[1] - 4 && o.y < spot[3] + 4);
      if (!clash) {
        taken.push(spot);
        ctx.fillStyle = css('--text');
        ctx.fillText(p.name, left, y);
      }
    }
    if (!hover) { tip.hidden = true; return; }
    const { p, x, y } = hover;
    tip.replaceChildren(h('div', {}, h('strong', {}, p.name)),
      h('div', {}, `${kmText(p.km)} ${compass(p.bearing)}, ${Math.round(p.bearing)}\u00b0`),
      p.text ? h('div', { class: 'muted' }, p.text) : '');
    tip.hidden = false;
    tip.style.left = `${Math.max(0, Math.min(size - tip.offsetWidth, x + 12))}px`;
    tip.style.top = `${canvas.offsetTop + Math.min(size - tip.offsetHeight, y + 10)}px`;
  }

  const nearest = (e) => {
    const b = canvas.getBoundingClientRect(), x = e.clientX - b.left, y = e.clientY - b.top;
    let best = null, d = 24;
    for (const hit of hits) {
      const now = Math.hypot(hit.x - x, hit.y - y);
      if (now < d) { d = now; best = hit; }
    }
    return best;
  };
  canvas.addEventListener('pointermove', (e) => { hover = nearest(e); draw(); });
  canvas.addEventListener('pointerleave', () => { hover = null; draw(); });
  canvas.addEventListener('click', (e) => { const hit = nearest(e); if (hit) onPick?.(hit.p); });
  new ResizeObserver(() => draw()).observe(box);
  return { box, draw, set(next) { places = next; hover = null; draw(); } };
}

/** Steps of the sequential hue for 0 to 1, for a waterfall. */
export function heat() {
  const low = css('--heat-0'), mid = css('--heat-1'), high = css('--heat-2');
  const rgb = (c) => [1, 3, 5].map((i) => parseInt(c.slice(i, i + 2), 16));
  const [a, b, c] = [rgb(low), rgb(mid), rgb(high)];
  return Array.from({ length: 64 }, (_, i) => {
    const t = i / 63, [from, to, f] = t < 0.5 ? [a, b, t * 2] : [b, c, t * 2 - 1];
    return `rgb(${from.map((v, k) => Math.round(v + (to[k] - v) * f)).join(',')})`;
  });
}
