// SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// /config/settings.ini of the radio (docs/specs/config-files.md): its text
// carries each setting's menu path, help, choices and range as comments, so
// the editor needs no table of its own.

import { bytesOf, textOf, LinkError } from './hostlink.js';

export const SETTINGS_PATH = '/config/settings.ini';

/** Sections: [{name, help, items: [{name, value, range, kind, min, max,
 *  step, where, text, choices: [{value, label}]}]}]. */
export function parseIni(text) {
  const sections = [];
  let section = null;
  let logical = [];
  for (const raw of text.split(/\r?\n/)) {
    const line = raw.trim();
    if (line === '') { logical = []; continue; }
    if (line.startsWith(';') || line.startsWith('#')) {
      const body = raw.replace(/^[;#] ?/, '');
      if (body.startsWith(' ') && logical.length) logical[logical.length - 1] += ' ' + body.trim();
      else logical.push(body.trim());
      continue;
    }
    const head = /^\[([^\]]+)\]\s*(?:;\s*(.*))?$/.exec(line);
    if (head) {
      section = { name: head[1], help: head[2] || '', items: [] };
      sections.push(section);
      logical = [];
      continue;
    }
    const eq = line.indexOf('=');
    if (eq < 0 || !section) { logical = []; continue; }
    const name = line.slice(0, eq).trim();
    const [value, range] = splitValue(line.slice(eq + 1));
    section.items.push(describe(name, value, range, logical));
    logical = [];
  }
  return sections;
}

function splitValue(rest) {
  rest = rest.trim();
  if (rest.startsWith('"')) {
    let value = '', i = 1;
    for (; i < rest.length && rest[i] !== '"'; i++) {
      if (rest[i] === '\\' && i + 1 < rest.length) i++;
      value += rest[i];
    }
    const tail = rest.slice(i + 1);
    return [value, tail.includes(';') ? tail.split(';').slice(1).join(';').trim() : ''];
  }
  const semi = rest.indexOf(';');
  return semi < 0 ? [rest, ''] : [rest.slice(0, semi).trim(), rest.slice(semi + 1).trim()];
}

function describe(name, value, range, logical) {
  const item = { name, value, range, kind: 'text', choices: [], where: '', text: '' };
  const num = /^(-?\d+)\.\.(-?\d+)(?: step (\d+))?$/.exec(range);
  if (num) {
    item.kind = 'number';
    item.min = Number(num[1]); item.max = Number(num[2]);
    item.step = num[3] ? Number(num[3]) : 1;
  } else if (/^hex/.test(range)) {
    item.kind = 'hex';
  } else if (/^text/.test(range)) {
    item.kind = 'string';
  }
  const texts = [];
  for (const l of logical) {
    if (/^-?\d+ = /.test(l)) item.choices = parseChoices(l);
    else texts.push(l);
  }
  if (texts.length && / > /.test(texts[0])) item.where = texts.shift();
  item.text = texts.join(' ');
  if (item.choices.length && item.kind === 'number') item.kind = 'choice';
  return item;
}

export function parseChoices(line) {
  const parts = line.split(/(?:^|, )(-?\d+) = /);
  const out = [];
  for (let i = 1; i + 1 < parts.length; i += 2) {
    out.push({ value: parts[i], label: parts[i + 1] });
  }
  return out;
}

/** Set 'section.key' (or a key found anywhere) in the INI text, adding the
 *  key at the end of its section when missing; as rtxctl config_set_line. */
export function setLine(text, name, value) {
  const dot = name.lastIndexOf('.');
  const section = dot < 0 ? '' : name.slice(0, dot);
  const key = dot < 0 ? name : name.slice(dot + 1);
  if (/[ ;"\\]/.test(value) || value === '') {
    value = '"' + value.replace(/\\/g, '\\\\').replace(/"/g, '\\"') + '"';
  }
  const lines = text.split('\n');
  let current = null, last = null;
  for (let i = 0; i < lines.length; i++) {
    const s = lines[i].trim();
    if (s.startsWith('[')) { current = s.slice(1, s.indexOf(']')); continue; }
    if (section && current !== section) continue;
    if (section && s) last = i;
    const eq = s.indexOf('=');
    if (eq >= 0 && s.slice(0, eq).trim() === key) {
      const rest = s.slice(eq + 1);
      let tail = rest;
      if (rest.trimStart().startsWith('"')) {
        const q = rest.indexOf('"');
        const end = rest.indexOf('"', q + 1);
        tail = end >= 0 ? rest.slice(end + 1) : '';
      }
      const comment = tail.includes(';') ? ' ;' + tail.split(';').slice(1).join(';') : '';
      lines[i] = `${key} = ${value}${comment}`;
      return lines.join('\n');
    }
  }
  if (!section) throw new LinkError(`${key}: not in settings.ini (use section.key to add it)`);
  const header = lines.findIndex((l) => l.trim() === `[${section}]`);
  if (last === null && header >= 0) last = header;
  if (last === null) lines.push('', `[${section}]`, `${key} = ${value}`);
  else lines.splice(last + 1, 0, `${key} = ${value}`);
  return lines.join('\n');
}

export async function readIni(link) {
  await link.configSave();   // What was changed on the radio a moment ago
  try {
    return textOf(await link.fsRead(SETTINGS_PATH));
  } catch (err) {
    if (err.status !== -2) throw err;
    return '';
  }
}

/** Change values {'fm.usb_sound': '1'} and have the radio apply them. */
export async function applyChanges(link, changes) {
  let text = await readIni(link);
  if (text === '') {
    try { await link.fsMkdir('/config'); } catch (e) { /* there */ }
  }
  for (const [name, value] of Object.entries(changes)) text = setLine(text, name, String(value));
  await link.fsPut(SETTINGS_PATH, bytesOf(text));
  return link.configReload();
}

/** Settings {name: item of parseIni()} read from the radio. */
export async function readSettings(link) {
  return Object.fromEntries(parseIni(await readIni(link)).flatMap((sec) => sec.items.map((i) => [i.name, i])));
}

/** The place set on the radio for one without a GPS fix, or null. */
export async function fixedPlace(link) {
  const s = await readSettings(link);
  if (s.gps_fixed?.value !== '1') return null;
  return { lat: Number(s.gps_fixed_lat.value) / 1e6, lon: Number(s.gps_fixed_lon.value) / 1e6 };
}
