// SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// An editable table of CSV rows: filter, add, delete, order, CSV out and in.
// Columns the page does not know are kept as they are.

import { bytesOf, parseCsv, textOf, toCsv } from './hostlink.js';
import { ask, h, download, pickFiles } from './ui.js';

const PAGE = 50;
const CHOICES_MAX = 100;   // Of a cell: more is a field to type in

/**
 * options:
 *   name      of the CSV file
 *   columns   [{key, label, hint, choices: [value | [value, text]],
 *              check(value, row) -> problem or null, wide}] in the order of a
 *              new file; choices may be a function giving them
 *   max       rows the radio takes
 *   newRow(rows)  -> {key: value} of a new row
 *   actions(row)  -> [{label, title, run}] of a row: {key: value}
 *   onChange()    after each edit
 */
export function csvTable(options) {
  const { name, columns, max = Infinity } = options;
  let header = columns.map((c) => c.key), rows = [], comments = [], page = 0, dirty = false;
  const known = new Map(columns.map((c) => [c.key, c]));
  const filter = h('input', { type: 'search', placeholder: 'Filter', 'aria-label': `Filter ${name}`,
    oninput: () => { page = 0; render(); } });
  const body = h('div', { class: 'scroll' });
  const info = h('span', { class: 'muted' });
  const pager = h('div', { class: 'row' });
  const box = h('div', {},
    h('div', { class: 'row' }, filter,
      h('button', { onclick: add }, 'Add'),
      h('button', { onclick: () => download(`${name}.csv`, text(), 'text/csv') }, 'Save CSV'),
      h('button', { onclick: load }, 'Open CSV...'), info),
    body, pager);

  const object = (row) => Object.fromEntries(header.map((k, i) => [k, row[i] ?? '']));
  const text = () => toCsv([header, ...comments, ...rows]);
  const problem = (key, value, row) => {
    const col = known.get(key);
    return col?.check ? col.check(value, object(row)) : null;
  };

  function changed() {
    dirty = true;
    paintInfo();
    options.onChange?.();
  }

  function paintInfo() {
    const bad = problems();
    info.textContent = `${rows.length}${max < Infinity ? ` of ${max}` : ''} ${rows.length === 1 && max === Infinity ? 'row' : 'rows'}${dirty ? ', changed' : ''}` +
      (bad.length ? `, ${bad.length} to correct` : '');
    info.classList.toggle('warn', bad.length > 0);
  }

  function problems() {
    const out = rows.length > max ? [`${rows.length} rows, the radio takes ${max}`] : [];
    rows.forEach((r, i) => header.forEach((k, c) => {
      const p = problem(k, r[c] ?? '', r);
      if (p) out.push(`row ${i + 1}, ${known.get(k).label || k}: ${p}`);
    }));
    return out;
  }

  function cell(row, c) {
    const key = header[c], col = known.get(key) || {};
    const value = row[c] ?? '';
    const label = `${col.label || key}, row ${rows.indexOf(row) + 1}`;
    const mark = (el) => {
      const p = problem(key, row[c] ?? '', row);
      el.classList.toggle('bad', !!p);
      el.title = p || col.hint || '';
      if (p) el.setAttribute('aria-invalid', 'true'); else el.removeAttribute('aria-invalid');
    };
    const set = (e) => { row[c] = e.target.value; mark(e.target); changed(); };
    let el;
    const choices = typeof col.choices === 'function' ? col.choices() : col.choices;
    if (choices && choices.length <= CHOICES_MAX) {
      const list = choices.map((o) => (Array.isArray(o) ? o : [o, o]));
      if (!list.some(([v]) => v === value)) list.unshift([value, value]);
      el = h('select', { 'aria-label': label, onchange: set },
        list.map(([v, t]) => h('option', { value: v }, t === '' ? '-' : t)));
      el.value = value;
    } else {
      el = h('input', { value, spellcheck: 'false', 'aria-label': label, class: col.wide ? 'wide' : '',
        oninput: set, onkeydown: move });
    }
    mark(el);
    return h('td', {}, el);
  }

  /** Up, down and Enter go to the same column of the next row. */
  function move(e) {
    const step = { ArrowDown: 1, Enter: 1, ArrowUp: -1 }[e.key];
    if (!step) return;
    const td = e.target.closest('td'), tr = td.parentElement;
    const next = step > 0 ? tr.nextElementSibling : tr.previousElementSibling;
    if (next) { e.preventDefault(); next.children[td.cellIndex].firstChild.focus(); }
  }

  function render() {
    const q = filter.value.trim().toLowerCase();
    const shown = rows.filter((r) => !q || r.join(' ').toLowerCase().includes(q));
    const pages = Math.max(1, Math.ceil(shown.length / PAGE));
    page = Math.min(page, pages - 1);
    const table = h('table', { class: 'edit' }, h('thead', {}, h('tr', {},
      header.map((k) => h('th', { scope: 'col', title: known.get(k)?.hint || '' }, known.get(k)?.label || k)),
      h('th', {}, h('span', { class: 'sr' }, 'Actions')))));
    table.append(h('tbody', {}, shown.slice(page * PAGE, (page + 1) * PAGE).map((row) => h('tr', {},
      header.map((_, c) => cell(row, c)),
      h('td', { class: 'acts' }, (options.actions?.(object(row)) || []).map((a) =>
        h('button', { title: a.title || '', onclick: a.run }, a.label)),
      h('button', { class: 'danger', title: 'Delete the row', 'aria-label': `Delete row ${rows.indexOf(row) + 1}`,
        onclick: () => { rows.splice(rows.indexOf(row), 1); changed(); render(); } }, '\u00d7'))))));
    body.replaceChildren(rows.length ? table : h('p', { class: 'muted' }, 'Empty.'));
    pager.replaceChildren(...(pages > 1 ? [
      h('button', { disabled: page === 0, onclick: () => { page--; render(); } }, 'Previous'),
      `Page ${page + 1} of ${pages}`,
      h('button', { disabled: page >= pages - 1, onclick: () => { page++; render(); } }, 'Next')] : []));
    paintInfo();
  }

  function add(_e, values = options.newRow?.(rows.map(object)) || {}) {
    rows.push(header.map((k) => String(values[k] ?? '')));
    changed();
    filter.value = '';
    page = Infinity;
    render();
    body.querySelector('tbody tr:last-child input')?.focus();
  }

  async function load() {
    const [file] = await pickFiles('.csv,text/csv');
    if (!file) return;
    set(await file.text());
    changed();
    render();
  }

  /** Take the text of a CSV; a first row without a known name is data. */
  function set(csv) {
    rows = parseCsv(csv).filter((r) => r.some((c) => c !== ''));
    const first = (rows[0] || []).map((c) => c.replace(/^\ufeff/, '').trim().toLowerCase());
    if (first.some((k) => known.has(k))) { rows.shift(); header = first; }
    else header = columns.map((c) => c.key);
    // A comment line of a hand-written file is kept, but is not a row
    comments = rows.filter((r) => r[0].startsWith('#'));
    rows = rows.filter((r) => !r[0].startsWith('#'));
    for (const c of columns) {
      if (!header.includes(c.key) && !c.optional) { header.push(c.key); }
    }
    for (const r of rows) while (r.length < header.length) r.push('');
    dirty = false;
    page = 0;
    render();
  }

  set('');
  return { box, set, add: (values) => add(null, values), text, problems, render,
    get dirty() { return dirty; }, set dirty(v) { dirty = v; paintInfo(); },
    get rows() { return rows.map(object); } };
}

/**
 * A table that is a file of the radio: the options of csvTable(), path, and
 * for a file that is not CSV decode(bytes) -> CSV text and encode(rows) ->
 * bytes. Returns {el, show(), table}.
 */
export function fileTable(app, options) {
  const { path, decode = textOf } = options;
  const table = csvTable({ ...options,
    onChange: () => { paint(); options.onChange?.(); } });
  const encode = options.encode || (() => bytesOf(table.text()));
  const write = h('button', { class: 'primary', onclick: save }, 'Write to radio');
  const state = h('span', { class: 'muted' });
  let loaded = false;
  const el = h('div', {}, options.note ? h('p', { class: 'muted' }, options.note) : null,
    h('div', { class: 'row' }, h('button', { onclick: () => load(true) }, 'Read from radio'), write, state), table.box);

  function paint() { write.disabled = !table.dirty || !app.link; }

  async function load(asked = false) {
    if (!app.link) return;
    if (asked && table.dirty && !await askDiscard()) return;
    await app.run(async () => {
      const data = await app.link.fsReadOrNull(path);
      table.set(data ? decode(data) : '');
      loaded = true;
      state.textContent = data ? path : `${path} is not there yet: writing makes it`;
      options.onLoad?.(table.rows);
    });
    paint();
  }

  async function save() {
    const bad = table.problems();
    if (bad.length) { app.toast(bad[0], true); return; }
    await app.run(async () => {
      await app.link.fsStore(path, encode(table.rows));
      table.dirty = false;
      app.toast(`${path} written`);
      options.onLoad?.(table.rows);
    });
    paint();
  }

  const askDiscard = () => ask('Discard the changes?', 'The table was changed here and not written.', 'Discard');
  app.on('disconnect', () => { loaded = false; paint(); });
  paint();
  return { el, table, load, show() { if (!loaded && !table.dirty) load(); else paint(); } };
}

// -- Checks of cells ---------------------------------------------------------------

export const checks = {
  text: (max, needed = false) => (v) => (needed && !v.trim() ? 'needed'
    : (v.length > max ? `${v.length} characters, at most ${max}` : null)),
  whole: (min, max, empty = true) => (v) => (v === '' ? (empty ? null : 'needed')
    : (/^\d+$/.test(v) && Number(v) >= min && Number(v) <= max ? null : `a whole number, ${min} to ${max}`)),
  number: (min, max, empty = true) => (v) => (v.trim() === '' ? (empty ? null : 'needed')
    : (Number(v) >= min && Number(v) <= max ? null : `a number, ${min} to ${max}`)),
};
