<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# M6: Band scope and fox hunt (branch `m6-scope-foxhunt`)

Branch from `m3-signal-dcs` at `2afe7f08`. Specs:
[band-scope](../specs/band-scope.md), [fox-hunt](../specs/fox-hunt.md),
[rssi-squelch-dbm](../specs/rssi-squelch-dbm.md). No reference repo was
opened. Separate from M4 scan (`m4-scan`): no shared code.

## Done
- core: `core/scope.c` (bin frequencies, steps, peak hold, marker, bar
  heights), `core/gps.c` distance and bearing, `core/foxhunt.c` (pitch from
  the level, maximum hold with position, beep timing). Tests `Band Scope
  Test`, `GPS Distance Test`, `Fox Hunt Test`.
- rtx: `OpMode_Scope` (`OPMODE_SCOPE` 12): RX only, retunes per bin with
  `radio_setRxFrequency()`, two sweep buffers swapped when full, listen on
  one frequency with the FM squelch. `rtx_getScopeSweep()` copies the last
  sweep under a mutex that `rtx.cpp` also holds while the scope frees its
  buffers.
- drivers: MD-UV3x0 and Linux `radio_setRxFrequency()`, `CONFIG_BAND_SCOPE`,
  `CONFIG_FOX_HUNT` in both hwconfig.h.
- core: settings appended (`scopeStep`, `scopeBins`, `scopeWaterfall`,
  `foxBeep`, `foxPitch`); state `scopeCenter`, `scopeFreq`, `scopeActive`,
  `scopeListen`, `fox`, `foxActive`, `hostRequest`, `hostRequestFreq`.
- ui: menu "Scope" (bars, peak line, marker, waterfall; keys: up/down/knob
  marker, 0 peak, Enter recentre VFO, # listen, * clear peaks, 1/3 step,
  4/6 bins, 7 waterfall; PTT leaves the scope first) and "Fox hunt"
  (now/max dBm, S units, meter, GPS distance/bearing to the maximum, beep;
  Enter/0 reset, # beep, 1/3 pitch range). `vp_tone()` beeps even with
  the key beep off.
- host link: `SCOPE` 0x62 and `FOX_HUNT` 0x63 (op byte), events 0x47 and
  0x48, `core/hostlink_scope.c`, `core/hostlink_foxhunt.c`, test `Host
  Link Scope and Fox Hunt Test`. rtxctl `scope` and `fox` commands, tests
  in `scripts/test_rtxctl.py`. MDUV380_HOSTLINK.md: 3.3a copied from
  `dc8552df`, operations, layouts, tutorial 2.11b.
- Checked: meson test 42/42, test_rtxctl 25 OK; openrtx_linux, mduv3x0p_mod,
  mduv3x0p, mduv3x0, md3x0, gd77, mod17, dm1701 build. Emulator: scope
  start/set/read/listen/stop, fox start/set/reset/stop, 15 scope events in
  3 s, 5 fox events in 3 s, screen back to VFO after stop.
- Sizes against `2afe7f08` (arm-none-eabi-size): mduv3x0p_mod flash +6780,
  RAM (.data+.bss) +216; mduv3x0p and mduv3x0 flash +6756, RAM +216.
  `size_report.py --compare` prints the region change against
  `size_baseline.json`, not against the compared ELF (+10836 there).

- Round 2 (user: make open choices settings), new commits on top of
  `d95a4f6e`: scope band wrap (stop/wrap), settle 500/250/1000/2000 us,
  keep or drop the 1st RSSI, peak decay 1/2/4 dB/hold, bar top
  -47/-37/-57/-67 dBm; fox hunt volume speaker/25/50/75/100 %
  (`CONFIG_BEEP_VOLUME`, `platform_setBeepVolume()`), top -40/-30/-50/-60
  dBm, beep period 600/300/1000/1500 ms; all appended to settings_t with
  today's behaviour as default; Settings > Scope & Fox menu (all 13
  scope and fox settings); host link SCOPE/FOX_HUNT SET and GET carry
  them (old short SET still works), sweep carries its wrap, EVENTS takes
  an optional period (scope 50-60000 ms, default 200; fox 100-60000,
  default 600); rtxctl `--wrap --settle --first --decay --top`, `--volume
  --top --beep-period`, `watch --period`.
- Round 2 checks: meson test 42/42, test_rtxctl 31 OK, every commit
  builds (linux, mduv3x0p_mod, mduv3x0); tip builds linux, mduv3x0p_mod,
  mduv3x0p, mduv3x0, md3x0, gd77, mod17, dm1701. Emulator: menu shown,
  values edited; host link SET/GET of every variant; wrapped sweep at
  173.9 MHz goes 173.9 then 400.0 MHz. Sizes against `d95a4f6e`: flash
  +2704 (mod) / +2692, RAM +16; against `2afe7f08`: mod flash +9484,
  RAM +232.

## In progress
- Nothing.

## Next step
- Radio checks below, after approval; then merge onto `mduv3x0p`.

## Decisions
- Sweep: 5 ms of bins then 5 ms sleep; 500 us settle after each retune,
  first RSSI after a retune discarded (reads full scale).
- Default step 12.5 kHz, 64 bins; steps 5 to 100 kHz, 32/64/128 bins.
- Bins outside the radio bands are −128 (not measured).
- Scope ignores PTT; the UI leaves the scope before TX (txDisable set while
  the scope is on).
- Fox hunt pitch: silent below the squelch, linear up to −40 dBm, three
  ranges; beep every 600 ms, 3 ms tone call skipped if a prompt plays.
- Host link: scope/fox events are switched on by their own op, not by
  SET_EVENTS mask bits; SET_EVENTS 0 and a failed write switch them off.
  Screen changes go to the UI through `state.hostRequest` (EBUSY while
  one is pending); opening one feature closes the other.
- Scope events at most 5 a second; fox events every 600 ms.

- Round 2: the three open questions became settings, and so did the
  peak decay, the bar top, the fox hunt top and beep period; event rates
  are a host link parameter of EVENTS, as they belong to the PC session.
  Kept fixed: sweep busy/idle 5/5 ms, listen period 30 ms, beep length
  75 ms, meter floor -127 dBm.
- Fixed beep volume: on the MD-UV3x0 the knob only sets the HR_C6000 DAC
  gain, so a fixed level puts its own value in that gain while a beep
  plays (a knob position: 50 % = knob half way). Key beeps while the fox
  hunt screen is open use it too.
- Settings: every new field reads 0 as today's behaviour (500 us is
  index 0). A settings block of the old size fails its CRC and loads the
  defaults anyway.

## Open questions
- None left in M6: undecided choices are settings with variants.

## Radio checks (not done: no flashing or TX)
- Settle 250/500/1000/2000 us with the 1st reading dropped and kept:
  which gives levels that match a slow single-channel reading.
- Wrap at 174/400 MHz and 136/480 MHz edges on the radio.
- Fox volume 25-100 % against the knob; does the gain change click.
- Scope on a known carrier: bin level matches the FM screen dBm.
- Sweep speed with 128 bins; no audio pops while sweeping.
- Listen opens on a carrier, closes under the squelch.
- PTT in the scope: scope closes, then normal TX on the channel.
- Fox hunt beep audible with key beep off; pitch follows the level.
- GPS distance/bearing on the MD-UV380 Plus with a fix.
