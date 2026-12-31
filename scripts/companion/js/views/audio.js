// SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The radio's USB sound card (a standard UAC1 device) through WebAudio:
// listen to what it records, play into it, send a file with the PTT held.

import { h, clear, download, wavBytes, dropZone } from '../ui.js';
import { parseIni, readIni, applyChanges } from '../settingsini.js';

export const id = 'audio';
export const title = 'Audio';

const RADIO_NAME = /openrtx|md-uv3|stm32 virtual comport/i;
const SOUND_MODES = ['Off', 'Radio', 'Mic'];
const TX_MODES = ['Off', 'PTT', 'Auto'];
const PRE_PTT_MS = 400;     // the radio keys before the audio starts
const POST_PTT_MS = 300;    // and the audio ends before the PTT lets go

export function init(root, app) {
  const sel = {
    input: h('select'), output: h('select'), mic: h('select'),
  };
  const level = h('div', { class: 'meter' }, h('i'));
  const levelText = h('span', { class: 'mono muted' }, '-');
  const spectrum = h('canvas', { width: 512, height: 120 });
  const waterfall = h('canvas', { width: 512, height: 180 });
  const monitor = h('input', { type: 'checkbox', onchange: () => { if (listen) listen.monitor.gain.value = monitor.checked ? 1 : 0; } });
  const listenBtn = h('button', { class: 'primary', onclick: toggleListen }, 'Listen');
  const recBtn = h('button', { onclick: toggleRecord, disabled: true }, 'Record');
  const recInfo = h('span', { class: 'muted' });
  const fileInfo = h('span', { class: 'muted' });
  const sinkNote = h('p', { class: 'muted' });
  const sendBtn = h('button', { class: 'danger', onclick: sendFile }, 'Send file (transmits)');
  const stopBtn = h('button', { onclick: stopPlay }, 'Stop');
  const modeState = h('div', { class: 'row' });
  const drop = h('div', { class: 'drop' }, 'Drop an audio file here, or ');
  const fileInput = h('input', { type: 'file', accept: 'audio/*', onchange: () => takeFile(fileInput.files[0]) });
  drop.append(fileInput);
  let buffer = null;       // decoded file
  let listen = null;       // {ctx, stream, analyser, monitor, proc}
  let recording = null;    // Float32Array chunks
  let play = null;         // {ctx, nodes, audio, onEnd}
  let raf = 0;

  const needsTx = () => !app.txAllowed;

  root.append(h('h2', {}, 'Audio: the radio\'s USB sound card'),
    h('p', { class: 'muted' }, 'Needs USB sound on (below). The radio shows up as a sound card named MD-UV390 Plus or MD-UV380 (older firmware: OpenRTX MD-UV380 or STM32 Virtual ComPort). The browser asks for microphone permission to read it.'),
    h('div', { class: 'card' },
      h('div', { class: 'row' }, h('button', { onclick: enable }, 'Enable audio devices'),
        h('label', {}, 'Radio input'), sel.input),
      h('div', { class: 'row' }, h('label', {}, 'Radio output'), sel.output),
      sinkNote),
    h('h3', {}, 'Radio USB sound settings'),
    h('div', { class: 'card' }, modeState,
      h('p', { class: 'warn' }, 'Auto keys the transmitter on any sound the PC plays into the radio. Changing USB sound reconnects the USB port: this page drops its link for a moment.')),
    h('h3', {}, 'Listen (radio RX or microphone to the PC)'),
    h('div', { class: 'card' },
      h('div', { class: 'row' }, listenBtn, h('label', {}, monitor, ' Monitor on PC speakers'),
        recBtn, recInfo),
      h('div', { class: 'row' }, level, levelText), spectrum, waterfall),
    h('h3', {}, 'Play into the radio'),
    h('div', { class: 'card' }, drop, fileInfo,
      h('div', { class: 'row' },
        h('button', { onclick: () => startPlay('file') }, 'Play file'),
        h('button', { onclick: () => startPlay('tone') }, 'Test tone 1 kHz'),
        h('label', {}, 'PC microphone'), sel.mic,
        h('button', { onclick: () => startPlay('mic') }, 'Pass through'),
        stopBtn),
      h('div', { class: 'row' }, sendBtn,
        h('span', { class: 'muted' }, 'Holds the PTT, plays the file into the radio, lets go at the end or on Stop. Needs Allow transmit and USB TX = PTT or Auto.'))));
  dropZone(drop, (files) => takeFile(files[0]));

  async function takeFile(file) {
    if (!file) return;
    await app.run(async () => {
      const ctx = new AudioContext();
      buffer = await ctx.decodeAudioData(await file.arrayBuffer());
      ctx.close();
      fileInfo.textContent = ` ${file.name}: ${buffer.duration.toFixed(1)} s, ${buffer.sampleRate} Hz, ${buffer.numberOfChannels} ch`;
    });
  }

  // -- Devices -----------------------------------------------------------------------

  async function enable() {
    await app.run(async () => {
      if (!navigator.mediaDevices?.getUserMedia) throw new Error('This browser has no audio capture (needs https or localhost).');
      const probe = await navigator.mediaDevices.getUserMedia({ audio: true });
      probe.getTracks().forEach((t) => t.stop());
      await refreshDevices();
    });
  }

  async function refreshDevices() {
    const devs = await navigator.mediaDevices.enumerateDevices();
    const fill = (select, kind, preferRadio) => {
      clear(select);
      const list = devs.filter((d) => d.kind === kind);
      select.append(h('option', { value: '' }, 'default'));
      for (const d of list) select.append(h('option', { value: d.deviceId }, d.label || d.deviceId.slice(0, 8)));
      const radio = list.find((d) => RADIO_NAME.test(d.label));
      if (preferRadio && radio) select.value = radio.deviceId;
      else if (!preferRadio) {
        const pc = list.find((d) => !RADIO_NAME.test(d.label));
        if (pc) select.value = pc.deviceId;
      }
    };
    fill(sel.input, 'audioinput', true);
    fill(sel.output, 'audiooutput', true);
    fill(sel.mic, 'audioinput', false);
    const can = 'setSinkId' in HTMLMediaElement.prototype;
    sinkNote.textContent = can ? '' : 'This browser cannot choose an output device: playback goes to the default one.';
  }

  // -- Listen ------------------------------------------------------------------------------

  async function toggleListen() {
    if (listen) { stopListen(); return; }
    await app.run(async () => {
      const constraint = { echoCancellation: false, noiseSuppression: false, autoGainControl: false };
      if (sel.input.value) constraint.deviceId = { exact: sel.input.value };
      const stream = await navigator.mediaDevices.getUserMedia({ audio: constraint });
      await refreshDevices().catch(() => {});
      const ctx = new AudioContext();
      const src = ctx.createMediaStreamSource(stream);
      const analyser = ctx.createAnalyser();
      analyser.fftSize = 2048;
      analyser.smoothingTimeConstant = 0.3;
      const monitorGain = ctx.createGain();
      monitorGain.gain.value = monitor.checked ? 1 : 0;
      const proc = ctx.createScriptProcessor(4096, 1, 1);
      const mute = ctx.createGain();
      mute.gain.value = 0;
      proc.onaudioprocess = (e) => {
        if (recording) recording.chunks.push(new Float32Array(e.inputBuffer.getChannelData(0)));
      };
      src.connect(analyser);
      src.connect(monitorGain).connect(ctx.destination);
      src.connect(proc);
      proc.connect(mute).connect(ctx.destination);
      listen = { ctx, stream, analyser, monitor: monitorGain, proc };
      listenBtn.textContent = 'Stop listening';
      recBtn.disabled = false;
      loop();
    });
  }

  function stopListen() {
    if (recording) toggleRecord();
    cancelAnimationFrame(raf);
    listen?.stream.getTracks().forEach((t) => t.stop());
    listen?.ctx.close();
    listen = null;
    listenBtn.textContent = 'Listen';
    recBtn.disabled = true;
    level.firstChild.style.width = '0';
    levelText.textContent = '-';
  }

  function toggleRecord() {
    if (!listen) return;
    if (recording) {
      const total = recording.chunks.reduce((n, c) => n + c.length, 0);
      const all = new Float32Array(total);
      let o = 0;
      for (const c of recording.chunks) { all.set(c, o); o += c.length; }
      download(`radio-${new Date().toISOString().replace(/[:.]/g, '-')}.wav`, wavBytes(all, listen.ctx.sampleRate), 'audio/wav');
      recording = null;
      recBtn.textContent = 'Record';
      recInfo.textContent = 'saved';
    } else {
      recording = { chunks: [], start: performance.now() };
      recBtn.textContent = 'Stop and save WAV';
    }
  }

  function loop() {
    if (!listen) return;
    const { analyser, ctx } = listen;
    const td = new Float32Array(analyser.fftSize);
    analyser.getFloatTimeDomainData(td);
    let sum = 0, peak = 0;
    for (const v of td) { sum += v * v; peak = Math.max(peak, Math.abs(v)); }
    const db = 20 * Math.log10(Math.sqrt(sum / td.length) + 1e-9);
    level.firstChild.style.width = Math.max(0, Math.min(100, (db + 80) / 80 * 100)) + '%';
    level.classList.toggle('hot', peak > 0.98);
    levelText.textContent = `${db.toFixed(0)} dBFS`;
    if (recording) recInfo.textContent = `${((performance.now() - recording.start) / 1000).toFixed(1)} s`;

    const bins = new Uint8Array(analyser.frequencyBinCount);
    analyser.getByteFrequencyData(bins);
    const show = Math.floor(4000 / (ctx.sampleRate / analyser.fftSize));   // 0 - 4 kHz
    const sc = spectrum.getContext('2d');
    const w = spectrum.width, ht = spectrum.height;
    const css = getComputedStyle(document.body);
    sc.fillStyle = css.getPropertyValue('--field'); sc.fillRect(0, 0, w, ht);
    sc.strokeStyle = css.getPropertyValue('--accent');
    sc.beginPath();
    for (let x = 0; x < w; x++) {
      const v = bins[Math.floor(x / w * show)] / 255;
      const y = ht - v * ht;
      if (x === 0) sc.moveTo(x, y); else sc.lineTo(x, y);
    }
    sc.stroke();
    const wc = waterfall.getContext('2d');
    wc.drawImage(waterfall, 0, 1);
    for (let x = 0; x < w; x++) {
      const v = bins[Math.floor(x / w * show)] / 255;
      wc.fillStyle = `hsl(${240 - v * 240}, 90%, ${8 + v * 50}%)`;
      wc.fillRect(x, 0, 1, 1);
    }
    raf = requestAnimationFrame(loop);
  }

  // -- Play ----------------------------------------------------------------------------------

  /** Start the source into the radio's output device; resolves when it ends. */
  async function startPlay(kind, onEnd) {
    stopPlay(true);
    if (kind === 'file' && !buffer) { app.toast('Choose an audio file first', true); return false; }
    return app.run(async () => {
      const ctx = new AudioContext();
      const dest = ctx.createMediaStreamDestination();
      const audio = new Audio();
      audio.srcObject = dest.stream;
      if (sel.output.value && audio.setSinkId) await audio.setSinkId(sel.output.value);
      const nodes = [];
      if (kind === 'file') {
        const src = ctx.createBufferSource();
        src.buffer = buffer;
        src.connect(dest);
        src.onended = () => finish();
        src.start();
        nodes.push(src);
      } else if (kind === 'tone') {
        const osc = ctx.createOscillator();
        const g = ctx.createGain();
        osc.frequency.value = 1000; g.gain.value = 0.3;
        osc.connect(g).connect(dest);
        osc.start();
        nodes.push(osc);
        osc.stop(ctx.currentTime + 3);
        osc.onended = () => finish();
      } else {
        const c = { echoCancellation: false, noiseSuppression: false };
        if (sel.mic.value) c.deviceId = { exact: sel.mic.value };
        const stream = await navigator.mediaDevices.getUserMedia({ audio: c });
        const src = ctx.createMediaStreamSource(stream);
        src.connect(dest);
        nodes.push({ stop() { stream.getTracks().forEach((t) => t.stop()); } });
      }
      function finish() {
        if (play && play.ctx === ctx) { stopPlay(); }
        if (onEnd) onEnd();
      }
      play = { ctx, audio, nodes, onEnd };
      await audio.play();
      return true;
    });
  }

  function stopPlay(quiet) {
    if (!play) return;
    const p = play;
    play = null;
    for (const n of p.nodes) { try { n.stop(); } catch (e) { /* ended */ } }
    p.audio.pause();
    p.audio.srcObject = null;
    p.ctx.close();
    if (!quiet && app.ptt.owner === 'audio') {
      setTimeout(() => app.ptt.release('audio'), POST_PTT_MS);
    }
  }

  async function sendFile() {
    if (needsTx()) { app.toast('Turn on Allow transmit first', true); return; }
    if (!buffer) { app.toast('Choose an audio file first', true); return; }
    if (!app.link) { app.toast('Not connected', true); return; }
    if (!confirm(`Transmit this file (${buffer.duration.toFixed(1)} s) on the radio's current frequency?`)) return;
    if (!(await app.ptt.hold('audio'))) return;
    await new Promise((r) => setTimeout(r, PRE_PTT_MS));
    if (!app.ptt.held) return;
    const ok = await startPlay('file', () => {});
    if (!ok) app.ptt.release('audio');
  }

  const prevReleased = app.ptt.onReleased;
  app.ptt.onReleased = (owner) => {
    if (owner === 'audio') stopPlay(true);
    prevReleased?.(owner);
  };

  // -- The radio's sound settings -------------------------------------------------------------

  async function loadModes() {
    await app.run(async () => {
      const sections = parseIni(await readIni(app.link));
      const find = (name) => {
        for (const s of sections) {
          const it = s.items.find((i) => i.name === name);
          if (it) return { section: s.name, value: Number(it.value) };
        }
        return null;
      };
      const snd = find('usb_sound'), tx = find('usb_sound_tx');
      clear(modeState);
      if (!snd || !tx) {
        modeState.append(h('span', { class: 'muted' }, 'This firmware has no USB sound settings.'));
        return;
      }
      const group = (label, def, names, modes) => h('div', { class: 'row' }, h('label', {}, label),
        names.map((n, i) => h('button', { class: def.value === i ? 'primary' : '', onclick: () => change(def, modes, i) }, n)));
      modeState.append(
        group('USB sound', snd, SOUND_MODES, 'usb_sound'),
        group('USB TX', tx, TX_MODES, 'usb_sound_tx'));
      // Firmware before 2026-12-26 has no speaker setting
      const spk = find('usb_sound_spk');
      if (spk) modeState.append(group('USB to speaker', spk, ['Off', 'On'], 'usb_sound_spk'));
      const at48 = find('usb_sound_48k');
      if (at48) modeState.append(group('USB at 48 kHz', at48, ['Off', 'On'], 'usb_sound_48k'));
    });
  }

  async function change(def, name, value) {
    await app.run(async () => {
      await applyChanges(app.link, { [`${def.section}.${name}`]: value });
      app.toast('Applied; the USB port may reconnect');
    });
  }

  app.on('connect', () => loadModes());
  app.on('disconnect', () => { clear(modeState); stopPlay(true); });
  app.on('status', () => {
    sendBtn.disabled = needsTx();
  });
  sendBtn.disabled = true;
  return { hide() {} };
}
