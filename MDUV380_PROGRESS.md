<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# MD-UV3x0: Work Progress

State of the work in [MDUV380_WORK_PLAN.md](MDUV380_WORK_PLAN.md), kept up
to date in the same commit as each change, so that work can resume from
here. Branch: `mduv3x0p-features`, from `mduv3x0p` at `5f2c3037`.

## Resume here

- **Handoff (2027-01-01, for a session on another PC):** the rules agreed with
  the user are in [session-rules.md](docs/progress/session-rules.md). The code
  is that of 990991f3; the entry below still holds, with these changes:
  - The three `TMPDBG` lines are on the branch `dmr-text-debug`, which is not
    to be merged. The radio runs that build.
  - The scripts for the USRP that were lost are back, in
    [scripts/usrp](scripts/usrp/README.md) (`play.sh`, `dmrdec.py`, `cmp2.py`,
    `spyplay.sh`, ...). Those for the pager board are not.
  - New: a test network for IP over M17 without a radio, or with a USRP:
    [m17-test-net.md](docs/specs/m17-test-net.md). Not tried yet with the USRP
    and a real radio; that is the next step for it.
  - Only with the user's PCs: the radio, the USRP with its recordings, the
    reference projects and the session logs. Without them the DMR fault can
    only be studied in the code; plan 11c (P, Q, X) needs no radio.
  - Full check at 0af6438f: all 14 targets build, 256 of 257 tests passed.
    `SSTV Save Test` failed once: a row of the picture was missing. It passed
    100 times in a row afterwards, 25 of them with busy processors. Likely the
    test, which feeds rows at a fixed pace; not proven.
- **Newest (02:20 on 2027-01-01): stopped in the middle of a fault in DMR text
  reception.** `mduv3x0p` at 990991f3 + this note, nothing pushed, no helper
  running, no branch or worktree open. The session was shut down at 02:15 during
  a test; its hourly report and loop ended with it.
  - **Uncommitted on purpose: three `trace_event` lines marked `TMPDBG`** in
    `OpMode_DMR.cpp` and `dmr_UV3x0.cpp`. The radio runs this build. Remove
    them before the next commit of code, then flash.
  - **The open fault:** an encrypted DMR text (header + 9 blocks, replayed from
    the USRP at 433.5 MHz) is never shown. The 6th burst of the packet, 300 ms
    after the header, comes out of the HR_C6000 with 28 to 49 wrong bits, other
    ones each time, yet the chip reports its CRC as good (`rxCrcOk`).
    - Not the signal: the SDR decodes the same recording without errors, and a
      shift of -900 to +900 Hz changes nothing.
    - Not the content: with bursts 6 and 8 swapped, or all 9 blocks the same, it
      is still the 6th burst that breaks.
    - Not our decoder: `dmr_data.c` and `dmr_sms.c` on the PC read the text from
      the right bytes. Not the replay protection (`/keys/state.csv` removed).
    - `msg_notice=0 msg_sound=0` does not help.
    - A file transfer (`xf`) replayed in the same build did arrive whole.
    - Not known: whether it is new since the merges of tonight, whether the
      own ID matters (the test that was cut off; no result), whether plain text
      of the same length breaks too.
    - Next: replay `en` with `dmr_id=2310001` and with 2319999 while
      `rtxctl.py spy` runs, compare with `xf`; then look for what the firmware
      does to the chip about 300 ms after a header; then try dc83c200.
    - Recordings: `openrtx-usrp/` on the USRP PC, `en.npy` (the text),
      `en_sw`, `en_all5`, `en_all7`, `xf.npy`; `shift.py` is there too.
  - **The full check has to run again.** After the last three merges the
    recorder test failed under load; 990991f3 fixes that and `recorder_send`
    passes, but the whole check has not run since.
  - Merged since 23:35: reports-profiles, flash-diet (77.7 KB freed),
    aprs-twist, comfort, leftovers, message-notice, mesh-air, large-modes (ALL
    mode, hotspot), color-code, packet-map, safety-transfer. All are in git log.
  - On the air OK: tone search (100 Hz), private DMR calls, talker alias with
    position, TX timer, all roger beeps, tone tail (120 and 180 degrees), APRS
    message with acknowledgement, FX.25 and IL2P, call alert and radio check
    with answers, file transfer by DMR, a mesh message received, KISS both ways,
    any colour code in simplex, ALL mode for DMR, M17 and Fusion.
  - Encrypted DMR text: sent encrypted (no clear text in it); receiving is the
    fault above. Sending a recording: not tried yet.
  - Channel "TEST ISM" is receive-only: use the VFO for tests that answer.
  - Still to try on the air: DG-ID, repeater, sending a recording, parrot,
    remote status, `tx_own` when dark, converter, roaming, missed calls,
    standby, browser by radio, noise squelch, FleetSync RX, OOK send, DCS tone
    search, NXDN 9600 TX, and the new batches: safe power on, power off when
    idle, night theme, boot picture, satellite page outdoors, offline map,
    scope, direction tone, packet map, 4800 baud packet, hotspot, transfer that
    goes on after a break, Fusion recordings, receive-only lock.
  - After that, plan 11c: P, Q, X; then the last step (outdated places).
  - **Restore the radio when the tests are over:** `net_air=0 dmr_ping_reply=0
    net_shell=0 net_air_share=2 gateway=0 parrot=0 aprs_ack=0 same_rx=0
    usb_sound=1 dmr_radio_check_reply=0 dmr_call_alert_ack=0 tx_own=0
    tx_in_menus=0 ui.display_timer=6`, tones of side B off; then `mode fm;
    freq 430; bandwidth 25; power 1000; dual a`. Side A has to show FM
    157.525 MHz, 12.5 kHz, 1 mW. Keep `dmr_id=2319999 script_tx_share=2`.
  - The test scripts `S/...` named below were in /tmp and are **lost** (`play.sh`,
    `dmrdec.py`, `quick.sh`, `home.sh`, `cmp2.py`, ...). Their text is in the
    session log `c34f8ecd-0dca-4162-a2fa-f510e2e390f3.jsonl` of
    `~/.claude/projects/`. Put the ones needed again into `scripts/`.
- **Before (23:35 on 2026-12-31): `mduv3x0p` with digital-modes, settings-save,
  companion-update, fixed-position, demo-files, more-receivers**, flashed;
  nothing pushed.
  - The voice encoder of DMR and Fusion had a wrong table: fixed, DMR measured.
  - On the air OK: NXDN, D-STAR both ways, P25 IDs, FLEX, DSC, ATIS, 406 MHz
    test beacons, RS41, DFM, SAME, APRS beacon from FM, VHF in all modes.
  - The own RIC of the radio is 8: pages to another RIC are dropped, as set. Set
    `pocsag_own_ric=0` for tests with 1234.
  - Being built: comfort (E), reports-profiles (F, G), leftovers (I, J, M).
  - Next: Fusion voice, settings save with a PTT, channel tools, the PC app with
    the radio, then the older list of MDUV380_TESTS.md.
- **Before (22:15 on 2026-12-31): six branches merged** (fm-codes, fm-call,
  upstream-fixes, aprs-beacons, channel-tools, web-pages); nothing pushed.
  - VHF tests at 169.4375 MHz, 1 mW: most tone modes were sent 6 kHz low on VHF,
    fixed and measured (within 0.4 kHz); 5-tone ID starts 200 ms after the
    carrier now. States by mode: item 11c U of the plan.
  - Being built: digital-modes, demo-files, companion-update, more-receivers,
    settings-save. To try on the radio: APRS beacons, web pages, channel tools,
    5-tone call, voice files after the new strings.
- **Before (21:05 on 2026-12-31): the work moved into the main checkout**, which
  is on `mduv3x0p` now. `mduv3x0p-features` is merged (documents only; its code
  was there in later versions). The worktree `integration` goes away when the
  SSTV series and the audit have ended; 49 merged worktrees are removed, their
  branches kept. Old uncommitted format edits: branch `old-format-edits`.
  - On the air OK too: Robot 72, PD90 (whole pictures, 2 ppm).
  - Two read-only agents: features of other firmwares, open items of old plans.
- **Before (21:00 on 2026-12-31): `mduv3x0p` at 9003d8b5 + docs**, all checks
  OK, flashed (the build of the dcs-rx branch, same code). Nothing pushed.
  - Merged: dcs-tx, dcs-rx (**DCS never worked**: the AT1846S takes a code only
    when TX or RX starts; now 023N, 023I, 754I sent without bit errors, and the
    squelch opens for the right code and polarity only), sstv-tx-modes (all 14
    modes can be sent, 0 B static RAM, 1.1 KB flash).
  - On the air with an own decoder: PD50, Scottie S2, Martin M2, whole pictures,
    timing within 2 ppm. MDC1200 ID of the radio decoded, checksum right.
  - Pager 9ffcd8d: the AFC no longer jumps, more of a web page arrives, 40 % of
    the long M17 packets are still lost at a strong signal.
  - Phone: the app with the tab Digi is installed (over the old one), not tried.
  - Decoders: `S/sstvd.py`, `S/mdc.py`, `S/hell.py`, `S/sw3.py` (DCS).
- **Before (20:50 on 2026-12-31): `mduv3x0p` at efb12522**, all checks OK,
  flashed. Nothing pushed. No agent running.
  - Merged: docs-features (docs/guide/features.md, all docs checked),
    vfo-b-reload (VFO B of settings.ini in use at once, CW text after 52
    characters, name on USB for file access).
  - On the air OK: SSTV Robot 36 received, SAME, DTMF 16 digits, APRS message
    sent, MDC1200 received, 5-tone both ways, roger beep High-low, CTCSS sent
    (71.9 Hz, 370 Hz deviation) and tone squelch (opens for its tone only).
    To put into docs/guide/features.md, limits.md, data-modes.md.
  - Open: DCS, nothing measured on the air with `vfo_b.tx_tone=D023N` set by
    the PC; look at the screen and try the menu. APRS acknowledgement (the pager
    has to send with TO N0CALL). Burst of the own MDC1200 ID not decoded yet.
  - Pager 8471ec6 flashed: first web page by M17 failed too. Sweeps to do are in
    the report: TRACK 1/0, DEV, FOC, MDM2, BS, then DMR.
  - Test helpers: `S/vfo.sh MODE` (VFO of side B, checks the screen),
    `S/sdrwav.sh`, `S/air.sh`, `S/subiq.py`, `S/dcs.py`, `S/tone.sh`.
- **Before (20:15 on 2026-12-31): `mduv3x0p` at dc4457e1**, all checks OK,
  flashed. Nothing pushed.
  - `tx-everywhere` merged: `tx_in_menus` (PTT in menus) and `tx_own` (TX without
    PTT: main screen, any screen, also when dark). On the radio in M17 with a
    menu open: each lets out its own kind only, with both off nothing. With "Any
    screen" messages and answers also go out while the PIN is asked for.
  - Browser (page, link, long page, back, form), terminal and IRC tested on the
    radio against servers on the PC at the cable: all OK. By radio: open.
  - Encrypted text (M17): the radio's opened on the PC with another library; the
    PC's opened by the radio; an older copy and a false sender told apart.
  - SSTV Robot 36 sent by the radio, decoded from the USRP: 240 lines, clean.
    The PC's PTT does not start SSTV, `sstv-send` does.
  - Pager at b3bd85d (OVER, 4 samples a symbol), flashed: web page by M17 still
    fails after the login question (401). Logs for its agent: `raw/`.
  - Cause measured with the USRP: the radio's long packets are good (frames
    192.0 symbols apart). The pager hears all 9 frames with 0 to 16 symbols
    wrong, all to the same side: an offset, not clock slips. "45 of 184 wrong"
    is what noise gives. Its agent works on that.
  - Pager b3bd85d: RTTY text without an error. DMR texts: one header of three,
    no block right.
- **Before (evening of 2026-12-31): `mduv3x0p` at 0d6207bb**, all checks OK,
  flashed. Nothing pushed.
  - `bug-hunt-6` merged: only the gateway sends on its channel (M17, DMR, APRS),
    a failed flash write no longer leads to a reset, contacts only does not hold
    the screen. On the radio: the gateway test again OK. Not tried there: a ping
    or beacon waiting while the gateway is away, a list of many contacts.
  - Remote status by M17: 3 of 3 answered, none with the setting off. Ask with
    the pager: DIGI IPADD/IPSEND, addresses 12.35.102.x on the air. `All` with
    the password: open.
  - Suspected, open: rtx thread stack (1790 of 2048 bytes in APRS), long file
    work in the UI thread (repeaters.csv, codeplug CSV).
  - Merged since fff605e9: leftovers, bug-hunt-5, usb-name (the radio is called
    MD-UV390 Plus on USB and in the host link; udev rule for programs that use
    the USB ID list; a message's mode is gone back from once), backup-name
    (backups under the old name are taken).
  - Tested on the radio: parrot after its fix; gateway POCSAG to M17 and back to
    POCSAG; rigctld (frequency, mode, limits, PTT refused without --allow-ptt);
    tone filter: its loop runs in FM (9 KB) and is freed. How it sounds was not
    checked. A USB sound recording cannot show it: USB sound takes the loop and
    the filter gives way (docs/specs/rx-filter.md).
  - `config set usb_sound=...` ended in a crash of rtxctl, as the radio connects
    to USB again. Fixed and merged (`config-usb`): rtxctl finds the radio by its
    name on USB, the emulator still comes first.
  - Running: `tx-everywhere` (from bug-hunt-6: PTT in menus, TX without PTT on
    any screen, both off), pager `digimodes` (c6ecf91 or later: SSTV send, APRS; not flashed).
- **Before (18:32, stopped by the usage limit): `mduv3x0p` at fff605e9**, all
  checks OK, **not flashed**: the radio runs f30e3c0f and hangs (parrot), it
  needs switching off and on, then flashing. Nothing pushed.
  - Merged since 17:55: bug-hunt-3 and -4, emcom-tools, fast-ram (fast RAM 86 %
    instead of 99), radio-address, find-channel (3.4 s to 0.3), parrot-fix.
  - Ready, not merged: `leftovers` (7b09ac2b, check OK, no conflicts).
    Running or paused: `bug-hunt-5` (schedule pairs, PTT while the gateway is
    away, endless reply head), pager `digimodes` (a236ebe or later, not flashed).
  - All agents have stopped. `bug-hunt-5` (33b8b09c, base f30e3c0f): full check
    NOT run, no ARM build, M17 tests not run: check before merging. Open there:
    fuzz netAir_rx and hostlink_fs; packets queued in M17 while the gateway is
    away may go out on its channel (suspected).
  - Pager image to flash: pager-digimodes-b9f49aa.bin (follows drift in M17,
    DMR frequency correction, RTTY by CRC, DMR data, MDC, 5-tone), PC tests
    only. Measure with DIGI HEX ON: web page with DIGI SET TRACK 1 and 0, DMR,
    RTTY. Not started: SSTV send, UI and app lines.
  - Tested on the radio: file writes 12 times faster (100 KB in 1.7 s),
    schedules with TX blocked, PACE, net control, address list, web pages, chat
    and command line at the cable, EV1527 from the SDR (11 times read).
  - Failed: the parrot hung the radio, rng_get() without its clock. Fixed, to
    be tried again: `$S/watch.py`, B210 `fmtone.npy` with gain 45 (30 is below
    the squelch).
  - Pager with f6ab85e: M17 pings 19 of 24 with DIGI SET DEV 2600, APRS 6 of 8,
    RTTY heard; DMR from the radio and a whole web page by M17 do not work yet.
  - The user's own 433 MHz remote: nothing heard in 10 minutes at 433.92.
  - To restore besides the list in MDUV380_TESTS.md: `parrot=0`,
    `parrot_id=1`, `net_shell=0`, `net_chat=0`.
- **Before (17:55): `mduv3x0p` at 474837ec**, flashed, all 14 targets and
  about 200 tests OK. Merged since net-services-air: decoders, quicker-checks (full
  check now about a minute), field-more, everyday-more, config-set (one setting in
  1 s), fec-interop, less-flash (voice codec tables, -49 KB),
  no-settings-sector (settings only in `/config/settings.ini`, 976 KB for the
  program), gaps-more, ook-rx, filters-rig, relay-more, afsk-level, net-clients.
  Nothing pushed.
  - Found on the air and fixed: FX.25/IL2P unreadable for others; tone modes
    (APRS, RTTY, CW, Hell, DTMF, SSTV) sent with 0.85 kHz of deviation, now 2.8.
  - Pager (`digimodes`, flashed db2f52f): its agent fixes frequency correction
    learning from broken frames, APRS receive registers (19=00, 10=F8), DMR and
    RTTY receive; then file transfer, mesh, DMR data, SSTV.
  - Agents running: `emcom-tools`, `bug-hunt` (both from merge-ook), pager.
  - Next: browser with login by radio, on-air tests of the merged features, a
    second address for the radio's page while the PC is on, `size_report.py`
    cannot read the new linker script, repeated encrypted text shows "Old
    copy" when only the answer was lost.
  - The radio is in a test state, see MDUV380_TESTS.md, "To restore".
- **Saved 2026-12-31 (dark mode, RX after TX):** `mduv3x0p` at aeccf2aa
  (merged: dark-mode, docs-guide, answers-test), 14 targets, 153 tests OK,
  flashed. **Fixed: after every transmission the receiver was off frequency**
  until the next configuration; DMR decoded nothing after a packet sent
  (docs/hardware-facts.md). Blackout "Everything", `standby_tx` "Answers".
  User guide in docs/guide/; its settings page is made by
  `scripts/settings_doc.py`, run it after every change of a setting. Note:
  50f48f24 and 22262b2e do not link one unit test, fixed in aeccf2aa. Running:
  `net-services`; pager project, branch `digimodes` (has the radio and the
  B210 for its tests). Both only see each other's carrier so far, no M17
  decode. Next: merge net-services, CSBK preamble.

- **Saved 2026-12-31 (battery saver):** `mduv3x0p` at acb01815 (merged:
  home-messages, rx-save), 14 targets, 153 tests OK, flashed (same source). F1
  short opens Messages. Settings > Security > Battery save (`rx_save`), off by
  default, tried on the air, see MDUV380_TESTS.md. Running in the background:
  branch `net-services` (TCP, HTTP server, pages by scripts, network
  password), `docs-guide` (docs/guide/), and in the pager project the branch
  `digimodes`. Next: merge those, then the CSBK preamble.

- **Saved 2026-12-31 (scripts on the radio):** `mduv3x0p` at adbaa63f
  (merged: automation), 14 targets, 152 tests OK, flashed (same source).
  `docs/specs/automation.md`, Tools > Scripts, `rtxctl.py script`. Tried on
  the radio, see MDUV380_TESTS.md; a script lost log lines written during a
  transmission, fixed. **The DMR carrier is not off:** FM and DMR in one
  recording lie within 0.1 kHz; the 1 kHz reported before was the USRP's own
  offset and a mean over uneven symbols. dmr_tx_shift_100hz stays 30. Next:
  CSBK preamble before DMR data (setting); after the hand check of the knob,
  the low power watch.

- **Saved 2026-12-31 (standby with the knob off):** `mduv3x0p` at 47b795d8
  (merged: standby, fm-pc-audio), 14 targets, 149 tests OK, flashed (same source). Settings
  > Security > Knob off: Stay on. Dark, silent, no keys, no TX, off after the
  time limit. Off by default. **Not tried with the knob: needs a hand**, see
  MDUV380_TESTS.md; that decides whether the low power watch makes sense. M17
  and YSF now end the over when TX gets disabled. Running: branch
  `automation` (background agent). FM with the PC's PTT sent the live
  microphone: now the PC's audio or silence, checked on the air at 433.5 MHz,
  1 mW. Next: DMR carrier offset and preamble.

- **Saved 2026-12-31 (all voice modes on the air):** `mduv3x0p` at 8ddca7a8
  (merged: host-ptt, dmr-admit,
  m17-pc-audio), 14 targets, 148 tests OK, flashed (same
  source). Found and fixed with the B210:
  - Talking in M17 restarted the radio: out of memory for Codec2, which does
    not check its allocations. Speech now frees the packet buffers.
  - YSF voice was never encoded (no memory for the thread), then had 50 ms
    gaps (CPU). The AMBE encoder takes 15 of every 20 ms: little is left.
  - M17 and YSF were 7 dB low in deviation, and too strong below 100 Hz. Now
    0.2 dB from ideal; a third of the M17 frames were lost before, now none.
  - DMR busy channel "Not on signal" ignored all but DMR signals.
  - The PC's PTT did nothing in M17 and YSF. In M17 it then sent the live
    microphone; now the PC's audio or silence, checked on the air. FM: see above.
  Both directions OK now: FM, DMR, DMR2, M17 (text, voice), YSF, POCSAG, APRS,
  RTTY. Refused PTT seen on the air: FM on a signal; DMR in a call, on a DMR
  signal, on an FM signal. Open: the gain was measured on this one radio, so
  it is for the Plus target only; the plain UV3x0 is as before. The level of
  RTTY, POCSAG and APRS uses the old gain and was not measured. The Codec2
  decoder leaves 788 B of its stack. DMR carrier and preamble as below. Not
  tried: repeater DMR, private calls, tones, SSTV, Hell text, file transfer.
  Radio settings restored, compared equal. Running: branch `automation`
  (background agent), scripts on the radio itself. Next: 10i.

- **Saved 2026-12-31 (on the air with the B210):** `mduv3x0p` at 8f2b1c68
  (merged: sdr-port, dmr-air), 14 targets, 147 tests OK, flashed. **DMR never
  transmitted on this radio before:** PC2, the RF transmit interrupt, is not
  connected, so the PA was never keyed. Now keyed by the slot time; the
  AT1846S stays in TX between bursts. Measured at 433.5 MHz, 1 mW: 7 of 7
  bursts of a text without a bit error, deviation 1860 Hz (1944 nominal).
  Both directions OK: DMR text and voice, FM, M17 text, POCSAG, APRS, RTTY.
  TX only: CW, DTMF. Open: DMR sits about 1 kHz above the FM carrier
  (dmr_tx_shift_100hz = 30); no CSBK preamble, so a receiver that is not yet
  synchronised loses the header and with it the text; the level at 1 mW
  wanders by 10 dB; repeater DMR not tried; DMR reply, refused PTT and tones
  not tried on the air. B210: other PC on the LAN, taken in turns with
  ~/SDR-IN-USE.txt through ~/openrtx-usrp/b210-run there. UHD "A:B" = RF B
  (Quansheng), checked by receiving: "A:A" hears 2.4 GHz. The decoder of the
  DMR bursts (dmrdec.py) is still in the scratchpad: clean it up into
  scripts/. VFO A holds a receive-only channel: test on side B. DMR ID
  2319999 is a made-up test ID. Remote recorded, see 10f: on-off keying is
  readable from the discriminator, 59 ms repeats, bits not decoded yet.

- **Saved 2026-12-31 (FM everyday):** `mduv3x0p` at f18bd621 plus a docs
  commit (merged: fm-everyday), 14 targets, 147 tests OK, flashed. Seen on the
  radio: DIRECT and REVERSE on a repeater channel, frequencies and tone. Only
  in unit tests: the refused PTT and the battery beep (TESTS 36). RT-4D
  251896 of 251904 B: even a longer help text there overflows, use a CONFIG_
  guard. Next: fixed position, DTMF in TX, then 10f.

- **Saved 2026-12-31 (DMR calls, survey):** `mduv3x0p` at 73144c97 (merged:
  dmr-calls), 14 targets, 146 tests OK, flashed. Seen on the radio: typing a
  target, picking a contact, the main screen line, SET_DMR. Not tried on the
  air: the answer, the refusal and the tones (TESTS 35). No DMR ID is set on
  the radio. Settings, VFO as before the test. Survey of the other firmwares:
  plan 10g and docs/feature-matrix.md 6. Next: the small items of 10g, then
  10f. Keys over the host link: the first one only wakes a dark display, and
  the queue is short, so wait 0.1 s between keys and look with `rtxctl.py
  screenshot`. The flash script's build_cm4 has the fresh image; the wrapped
  one in build_int_cm4 is from 24 December.

- **Saved 2026-12-31 (host link stack, import):** `mduv3x0p` at e3f858b8 (merged:
  hostlink-stack), 14 targets, 145 tests OK, flashed. RT-4D 251896 of 251904
  B: 8 left. The user's codeplug was used for the import test and put back
  (same bytes); copy in the integration worktree, `build_logs/hlstack/before`.
  ARM builds there: `build_int_cm4` (its `build_cm4` belongs to the flash
  script, which mounts the tree at /src). Asked by the user: compare again
  with RadioFoundry and the other firmwares of the series. Next: plan 10f.

- **Saved 2026-12-30 (bug hunt, weak M17 signals):** `mduv3x0p` at f25dec7a
  (merged: bug-hunt-2, m17-soft), build_all before the last one-line fix: 14
  targets OK, 138 tests OK; after it only the MD-UV3x0 Plus mod image and the
  Linux program were built. Flashed; in M17 mode heap 42 KB and rtx stack
  908 B free, no crash. Nothing pushed, nothing transmitted. Simulated: about
  1 dB for voice and packets; not measured on the air. The user approved the
  whole list of plan item 10c, parrot repeater and encryption included;
  encryption with a switch in the settings that turns it off at runtime.
  Then m17-arq: confirmed M17 packets, merged and flashed, `mduv3x0p` at
  e98b19a8; build_all 14 targets OK, 139 tests OK; heap free 27 KB in DMR,
  40 KB in M17 (docs/memory-use.md). Between two emulators, at normal speed, 2.6x and 5x, the answer
  names exactly the damaged frames; the whole exchange with the frames sent
  again ran only in the unit test. Helper: `build_logs/iparq.sh` (SP, LOSE).
  Then m17-auto-speed, merged and flashed, `mduv3x0p` at e499eb19: 14 targets
  OK, 140 tests OK. Then m17-compress, merged and
  flashed, 4b4f3833, 141 tests OK, 39608 B heap free in M17. The user:
  "do them all", "autonomously": items 10c and 10d without asking.
  Then m17-bundle, merged and
  flashed, 69ad42d9, 142 tests OK, 35200 B heap free in M17. Branch
  file-share (a file to a talkgroup) is built as step `share`.
  Then file-share, merged and
  flashed, e08c9d5b, 144 tests OK. Then auto-key-lock
  (e1bdd484) and mic-vox, merged and flashed 2026-12-31, `mduv3x0p` at
  dee64ef3: 14 targets OK, 144 tests OK, RT-4D image 251872 of 251904 B (32 B
  left), M17 heap 35200 B and rtx stack 820 B free, no crash. mic-vox also
  fixes the TX timer in rtx.cpp: with an even ms at the start, an over with a
  timer (latched PTT, USB VOX, tx_timer_end) could end at once. In the
  emulator 3 s of tone key overs of 4 s, one after another. Not tried with
  speech on the radio. settings.ini keeps the old comment "0..255" for
  vox_level until the radio writes the file again.
  Then near-repeater, merged and flashed, 30744cce: 14 targets OK, 145 tests
  OK, RT-4D 251888 of 251904 B (16 B left: the next change that adds to it
  needs room made first). The list is /gps/repeaters.csv, as the factory
  codeplug has no position. Then diag-page, merged and flashed, e109d9b0:
  14 targets OK, 145 tests; the Diagnostics page looked at on the radio. It
  shows the host link thread with only 276 bytes of stack left (plan item 11).
  Stopped here on 2026-12-31, PC turned off: nothing half done, no branch
  open, `mduv3x0p` at e109d9b0 is on the radio, nothing pushed.
  Next, in this order: host link stack (172 bytes left) and the slow large
  codeplug import (plan item 11); the decoder measurement and the first
  decoders (plan item 10f, asked for by the user); then satellite passes and
  the rest of 10c.

- **Saved 2026-12-30 (IP over M17, fast frames):** `mduv3x0p` at 78e8ec0d
  (merged: m17-ip, m17-fast), build_all: 14 targets OK, 138 tests OK, the new
  ones also with the address sanitizer; flashed, voice words uploaded, nothing
  pushed, nothing transmitted. A ping and its answer pass between two emulators
  in M17, at normal speed and in fast frames (2.6x, 5x). On the radio: heap
  42 KB free in M17, steps of the fast reception timed (22 ms of 40 for the
  first frame at 5x). Not tested: anything on the air; whether the radio passes
  9600 and 12000 symbols/s. Next: the bug hunt (item 11), then 11b.

- **Saved 2026-12-30 (network tools, Snake and Blocks by radio):**
  `mduv3x0p` at d89d95e5 (merged: net-tools, games-versus,
  bug-hunt: config set after a mode change), build_all: 14
  targets OK, 137 tests OK, the new ones also with the address sanitizer;
  flashed, voice words uploaded, no crash, nothing pushed. Tested between
  processes, with lost packets for Snake; seen in emulator screenshots. Not
  tested: anything between two radios on the air, Ping and the new game
  screens on the radio itself. `rtxctl.py dfu` before
  `build_flash_mduv3x0.sh`, else it finds no radio. Next: go on with the bug hunt (item 11).

- **Saved 2026-12-30 (games):** `mduv3x0p` at 1da6da65 (merged: games),
  build_all: 14 targets OK, 136 tests OK, the new ones also with the address
  sanitizer; flashed, new voice words uploaded, nothing pushed. Between two
  radios: whole games in tests with two processes and lost packets; in the
  emulator the APRS and M17 invitation is sent as audio and read back. The
  DMR carrier is tested only up to the frames. On the radio: Games opens,
  chess at Hard answered three opening moves within half a second each;
  later positions and the speed of the moving games were not looked at.
  Host link keys: the first key only wakes a dark screen, and the up key then
  tunes; look at a screenshot before sending more. Next: network tools
  (ping) on the radio, then the bug hunt.

- **Saved 2026-12-30 (large home screen, boot screen):** `mduv3x0p` at
  b26d913d (merged: large-home), build_all: 14 targets OK, 127 tests OK;
  flashed, nothing pushed. Seen in emulator screenshots, Frequency also on
  the radio; not seen: the boot screen on the radio, a real call. Next: item
  10, games.

- **Saved 2026-12-30 (KISS on the serial port):** `mduv3x0p` at defa7276
  (merged: kiss-serial), build_all: 14 targets OK, 127 tests OK; flashed,
  nothing pushed. Sent and received in the emulator byte for byte; on the
  radio frames are taken but not sent with KISS TX off, no crash. Not tried:
  a real KISS program, the air. Next: item 9, large home screen and boot
  screen with the callsign.

- **Saved 2026-12-30 (RX audio bandwidth):** `mduv3x0p` at 655aea0d (merged:
  rx-bandwidth, a script and docs only, so the radio keeps 5ba5ff3f).
  Item 7 is done. Next: item 8, raw KISS on the USB serial port.

- **Saved 2026-12-30 (sending MDC1200):** `mduv3x0p` at 5ba5ff3f (merged:
  msk-id-tx), build_all: 14 targets OK, 127 tests OK; flashed, nothing
  pushed. `fsync-mdc1200-decode` reads the burst; nothing was transmitted.
  Overview for the user: `MDUV380_REPORT.md`, update it with each merge.
  Next: the RX audio bandwidth, the last piece of item 7.

- **Saved 2026-12-30 (MDC1200, FleetSync):** `mduv3x0p` at fcd26efe (merged:
  msk-id, receiving only), build_all: 14 targets OK, 127 tests OK; flashed,
  nothing pushed. The packets made by our encoder are read by the
  independent `fsync-mdc1200-decode`; on the radio all decoders run beside a
  USB sound recording without a gap, no ID received from a radio yet. Next
  in item 7: sending MDC1200/FleetSync IDs (setting, off by default) through
  the MCU audio path, then the RX audio bandwidth.

- **Saved 2026-12-30 (5-tone callers):** `mduv3x0p` at 85596cc2 (merged:
  selcall-rx), build_all: 14 targets OK, 126 tests OK, the new ones also with
  the address sanitizer; flashed, nothing pushed. On the radio the decoder
  runs (7.8 KB of heap in FM, freed in DMR, no crash), but no ID was received
  yet. Next in item 7: MDC1200 / FleetSync, spec first; it can listen where
  `core/fm_rxid` does.

- **Saved 2026-12-30 (compressed UDP headers):** `mduv3x0p` at e0991d8f
  (merged: dmr-udp-compress), build_all: 14 targets OK, 122 tests OK, the
  new tests also with the address sanitizer; flashed, nothing pushed. Item 6
  is done but for its tests on the air. Next: item 7, the RX audio tap
  (selcall decode, MDC1200).

- **Saved 2026-12-30 (USB network card):** `mduv3x0p` at cc091601 (merged:
  usb-network), build_all: 14 targets OK, 121 tests OK, the new tests also
  with the address sanitizer; flashed, nothing pushed. Next: stage 4 of item
  6, compressed UDP/IP headers.
  - Tested with the radio on this PC: address by DHCP, ping, host link over
    UDP, Esc back to the serial port, memory freed. NOT tested: Windows,
    macOS, anything on the air (TESTS 24).
  - While USB Network is shown there is no serial port. To leave it from the
    PC: `rtxctl.py -p udp key esc`, twice when the display sleeps, since the
    first key only wakes it.
  - Linux reads the "connected" notification only once the interface is up:
    the driver must leave it queued, not time it out.

- **Saved 2026-12-30 (confirmed DMR data):** `mduv3x0p` at 009ca0d5
  (merged: ip-over-dmr, dmr-confirmed), build_all: 14 targets OK, 118 tests
  OK, the DMR data tests also with the address sanitizer; flashed, nothing
  pushed. Next: stage 3 of item 6, the USB network card, then stage 4,
  compressed headers.
  - NOT checked: anything on the air, not even that the HR_C6000 takes
    blocks of rates 3/4 and 1 (TESTS 23).
  - On the radio: DMR, DMR2 and FM start and receive, no crash. In DMR
    30 KB of heap are free; the rtx stack peak is 768 of 2060 bytes, without
    a transmission.
  - A new word in a settings help text needs `vpc_tool.py words
    voicewords.vpw` and `rtxctl.py voice` (68 s); a test fails otherwise.
  - `build_cm4` of the integration worktree belongs to
    `build_flash_mduv3x0.sh` (root, mounted at /src): ninja through
    devcontainer.sh fails there and leaves the old image. Use the script,
    and look at the time of the image before flashing.
  - Kept out of /tmp, in `.claude/tools/saved-2026-12-28/`: `drive.py` (keys
    and screenshots over the host link; its output folder must exist),
    `usbmode.py`, the emulator step files (`emu/`), and the backups of the
    radio's codeplug and settings.

- **Saved 2026-12-28 (recorder sends):** `mduv3x0p` at 24a0cffe (merged:
  recorder-stage2), build_all: 14 targets OK, 116 tests OK, the new tests
  also with the address sanitizer; flashed. Next: item 6, ip-over-dmr. The
  parrot repeater of item 5 waits for approval.
  - Checked in the emulator: a `.c2` in FM transmits for its length; a WAV
    in M17 comes out of the baseband with the frames of a direct encoding.
  - NOT checked: anything on the air, and DMR sends at all (the emulator
    has no DMR; only its codec thread is tested, with a fake vocoder).
    The radio played a `.c2` after the change, no crash.
  - Codec2 decoder thread: 15596 of 16384 bytes of stack used. Keep
    buffers off that stack. The AMBE encoder was never measured.
  - The emulator's M17 modulator does not run in real time: a converted
    send has long runs of silent frames there, not on a radio.
  - The M17 replay tool missed 3 of 640 noise-free frames of that file,
    each at the edge of silent frames: not looked into.

- **Saved 2026-12-28 (signal log):** `mduv3x0p` at 208d5b5c (merged:
  gps-survey), build_all: 14 targets OK, 115 tests OK; flashed. Future item
  4 is done; next is item 5, voice-recorder stage 2 (its parrot repeater
  transmits: ask first), then item 6.
  - The log was checked in the emulator with a moving GPS and a changing
    level. On the radio the GPS was switched on for some minutes indoors:
    no satellites, so no file was written there yet (TESTS 21).
  - A scan or dual watch leaves no lines: every change of frequency starts
    the mean again.
  - `rtxctl.py stacks` prints size, peak, free: the main thread uses 1100
    of 4096 bytes. Earlier notes read the peak as what was left.
  - `scan skip-clear` also clears the skip marks the user set (channel 1);
    put `scan_skip` back from a settings backup instead. Keys sent on the
    main screen move the VFO: take a screenshot first.

- **Saved 2026-12-28 (trip computer):** `mduv3x0p` at 0d43e2b1 (merged:
  gps-trip), build_all: 14 targets OK, 114 tests OK; flashed. Figures
  checked in the emulator with a temporary moving GPS (10 m/s north, not
  committed); on the radio only the screen (its GPS is off). Speeds are cut
  to whole knots by core/gps.c, so the top speed reads up to 1.9 km/h low.
  The trip is kept in RAM only: gone at power-off. Next in Future item 4:
  coverage survey. The notes below still hold, except the commit.

- **Notes of 2026-12-28, all open points in one place** (`mduv3x0p` at
  1ae4b8c6, flashed, nothing pushed):
  - Needs the user: USRP back on USB (scope Auto listen, TESTS 18);
    waypoints outdoors with GPS on (19); APRS telemetry and M17/SSTV receive
    while a PC records (17); ear check B15 and on-air checks B16; the volume
    knob and cluttered message screens questions; sign-off of the commits
    before any pull request.
  - Not done: scan lists of the factory TYT codeplug are not imported;
    waypoints cannot be renamed on the radio, only in the CSV file. Deleting
    one on the radio rewrites the file: comments and bad lines are lost.
  - Scan: with every channel of a list skipped or left out, the zone is
    scanned instead. After a scan ends the radio needs up to 0.5 s to tune
    back, so a script must wait before it reads the frequency.
  - Radio: codeplug and settings restored after the tests; settings.ini
    gained only new keys at their defaults (scan_delete, scope_capture,
    scan_list_off). Its GPS is off; channel 1 is marked skip and priority.
  - The first USB audio fix made the radio reboot once (RTTY while
    recording); the crash log head was not read. The replacement passed the
    same runs and 45 mode changes.
  - Emulator: `emu_run.sh` needs absolute paths in the devcontainer, a fresh
    volume needs `config set section.key=value`, its GPS is a fixed position
    and is off until gps_enabled=1; it simulates one carrier (`emu:rssi N`).
  - Disk: 99 % full, 31 GB free after removing the Meson directories of
    usb-rate, usb-spk, msg-menu-pages and volume-lock (merged). Docker shows
    about 27 GB reclaimable, not touched: it may belong to other projects.

- **Saved 2026-12-28 (night, last):** `mduv3x0p` at 1ae4b8c6 (merged:
  gps-waypoints), build_all: 14 targets OK, 113 tests OK; flashed. The flow
  (mark, list, navigate, delete) was checked in the emulator, which has a
  fixed position; on the radio only the screens (its GPS is off). Next in
  Future item 4: trip computer, then coverage survey.

- **Saved 2026-12-28 (end of day):** `mduv3x0p` at 621098e4 (merged:
  scan-lists), build_all: 14 targets OK, 112 tests OK; flashed and checked
  on the radio: list made in the editor, scanned, stay on a channel inside
  and outside the zone; the radio's codeplug and settings restored after.
  Plan Future item 3 is done; next is item 4, field-tools.
  Note: the main menu remembers its last entry, so scripted keys need a
  screenshot before they rely on the cursor.

- **Saved 2026-12-28 (late night):** `mduv3x0p` at f22fc93a (merged:
  scope-listen), build_all: 14 targets OK, 112 tests OK; flashed. The
  capture was checked in the emulator (its one simulated carrier); on the
  radio only that noise does not trigger it: the USRP was not on USB and no
  signal was on the air. Next in Future item 3: scan lists.

- **Saved 2026-12-28 (night):** `mduv3x0p` at b37c15e5 (merged: scan-exclude),
  build_all: 14 targets OK, 112 tests OK; flashed and checked over the host
  link and on the screen: a channel left out stays out of the next scan, `*`
  in the channel list puts it back. Next in Future item 3: listen on
  capture, then scan lists.

- **Saved 2026-12-28 (late):** `mduv3x0p` at 6555fb2c (merged:
  usb-audio-priority, aprs-telemetry), build_all: 14 targets OK, 112 tests
  OK; flashed and checked while recording from the sound card: SSTV, M17
  and RTTY take the audio and give it back, DMR leaves it, 45 fast mode
  changes without a crash. Plan Future item 2 is done; next is item 3,
  scope-scan-extras.
  Notes: do not take a running stream's path by priority with another
  stream of the same input: audio_stream.c reuses the slot at once and the
  old thread hangs (watchdog reset, seen on the radio). Stop the owner and
  wait for it, as usbSound_takeLoop() and usbSound_setMode() do.
  The 57 screenshots in /screens were deleted with the user's approval.

- **Saved 2026-12-28 (night):** `mduv3x0p` at 3a8f06b7 (merged:
  codeplug-rxgroup-m17, ook-preset-frequency, usb-vox-hang,
  fs-list-timeout), build_all: 14 targets OK, 112 tests OK; flashed
  openrtx_mduv3x0p_mod before the last merge, which changes PC scripts
  only. Checked on the radio, receive only: an RX group list written from
  the editor, OOK mode tuned to a preset's 433.920 MHz and back, the USB
  VOX row. Not checked: MDUV380_TESTS.md B16. Next: plan Future item 2,
  the notice when SSTV mode takes the PC's USB audio, then Mic-E
  telemetry.
  Notes: `rtxctl config export` overwrites /config/*.csv on the radio.
  /screens holds 57 screenshots (2.3 MB, volume 94 % full): ask the user
  before deleting any. The branches live in the worktree read-aloud.

- **Saved 2026-12-28 (evening):** `mduv3x0p` at 2e7512f4 (read-aloud and
  prompts-on-volume merged), build_all: all 14 targets OK, 111 tests OK;
  flashed openrtx_mduv3x0p_mod, booted, both voice files are on the radio
  in /voice. Checked over the host link: the help page is read (decoder
  running), F1 stops and restarts it, lowest free heap 19 KB, UI stack
  1728 of 3596. Not judged by ear: MDUV380_TESTS.md B15. Voice level is
  back at Off. Next: plan Future item 2, codeplug on the radio (M17
  fields, RX group and scan list contents, zone side B).
  Notes: the branch prompts-on-volume lives in the worktree read-aloud.

- **Saved 2026-12-28:** `mduv3x0p` at 7812e7cb (blackout merged: 4
  commits on branch `blackout`), build_all: all 14 targets OK, 109 tests
  OK; flashed openrtx_mduv3x0p_mod and booted. Not yet checked on the
  radio: MDUV380_TESTS.md B14 (Security page is the last Settings entry).
  Next: plan Future item 2 (small open pieces), top to bottom, starting
  with "read aloud" (voice prompts read the help pages).
  Notes: scripts/devcontainer.sh needs absolute paths (`sh
  $PWD/scripts/build_all.sh $PWD step`); radio_shots.py lives only in
  this checkout and imports the old rtxctl here: run a copy pointing at
  the integration worktree's scripts/. The integration build_cm4 is made
  by the flash script as root (remove via docker before build_all).
  Telegram plugin disconnected this session (ask for /mcp). The main
  checkout has uncommitted clang-format column collapses (dcs.h, dcs.c,
  dmr_UV3x0.cpp, ...) from an earlier session: not committed, they undo
  intended alignment.

- **Saved 2026-12-26 (night):** `mduv3x0p` at 61041572, flashed and
  running. Merged since 84c778bd: selcall, dcs-search, mic-e, pin-lock.
  The radio has no PIN set (pin = "" in settings.ini). Next from plan
  Future list in MDUV380_PLAN.md (2026-12-26), top to bottom. Item 1,
  blackout, was designed but has no code and no branch: a setting
  `blackout` (Off/LEDs/LEDs+screen, 2 bits in a new byte after `pin`)
  on Settings > Security; an rtx wrapper (rtx_ledOn/Off, honouring a
  flag from rtx config, LEDs off once when it turns on) replacing the 51
  platform_ledOn/Off calls in 10 OpModes; "screen" skips the RX/TX
  backlight wake in ui.c (`txOngoing || rtx_rxSquelchOpen()`). Radio:
  FM 433.475, no PIN. Telegram reconnected.
  Questions to ask: memory pending-questions.md.

- **Saved 2026-12-26 (evening):** `mduv3x0p` at 84c778bd, flashed
  (after a cable replug; earlier flashes dropped off USB mid-erase).
  roger-beep merged and its menu checked on the radio; the Messages
  pages checked. USRP not available: all pending radio tests are in
  `MDUV380_TESTS.md`. Next: plan "Now" item 6 (DCS search, 5-tone,
  MDC1200, ...).

- **Saved 2026-12-26 (late):** `mduv3x0p` at f93bca33 (integration
  worktree), NOT flashed since 89ba07a7. Merged today: config-first,
  pocsag-save (+ test fix fc321761), rec-level, help-scope-rec,
  volume-lock, msg-menu-pages (Messages menu in pages; user: "message ui
  is too cluttered"; build_all ALL OK). First on resume: build
  integration and flash openrtx_mduv3x0p_mod, check the pages on the
  radio with `scripts/radio_shots.py OUT esc,esc,esc
  enter,down,down,down,enter shot:menu`, and ask the user if other
  message screens are cluttered (13-mode list after New Message, inbox
  rows).
  Open question to the user: does the volume get loud right after
  silence and then quieter when turning up from the minimum? If yes,
  HR_Cx000::setDacGain encodes negative gains wrongly (low 5 bits of
  two's complement beside sign bit 0x40) - fix the mapping.
  Next after that (plan "Now" item 6): roger beep (OpMode_FM TX end),
  blackout (needs a wider F1 action field or a MONI combo), PIN, DCS
  search, 5-tone, MDC1200, ... Radio settings now: squelch -70,
  usb_sound=1, usb_sound_spk=1.

- **All merged (2026-12-25):** `mduv3x0p` at d1a56ff4, flashed; no
  branch waiting, no agents. Next and checks: MDUV380_PLAN.md "Now".
  rtxctl: use `-p /dev/serial/by-id/usb-OpenRTX_*` (the radio may come
  back as ttyACM1). Before build_all or the flash script, remove
  build_cm4/build_cm7 via docker, whoever owns them. A new UI string needs
  `python3 scripts/vpc_tool.py sync voiceprompts.vpc` on the host
  (espeak-ng is not in the devcontainer), or test_vpc_tool fails.

- **Plan:** the task list is `MDUV380_PLAN.md` in this checkout (moved
  out of the hidden `~/.claude/plans/` draft on 2026-12-25); update it
  whenever a branch finishes.

- **USB sound card (2026-12-25):** `mduv3x0p` at `f9790d76`: stage 1
  (recording over UAC1) merged, not yet flashed: the radio stopped
  answering the host link; a background watch flashes it when it is in
  DFU. Test: `arecord -l`, `arecord -D hw:N -f S16_LE -r 48000 -c 1`.
  Also merged: ui-safety (18), scope-scan (17). Agent on 8 (help).

- **USB storm fixed (2026-12-25):** `mduv3x0p` at `868df4de`. Codec2
  memos lost seconds: the ST USB driver left the TX FIFO empty interrupt
  on while the PC did not read the port, starving all threads (also the
  likely "froze on USB plug" cause). Fixed in usb_dcd_int.c. The flash
  script now leaves DFU itself (DfuSe leave). Also merged: dma-flags,
  rtxctl-script (item 19). key-assign (12b) runs as the one agent.
  Flash 868df4de awaits approval.
- **Codec2 fits (2026-12-25):** `mduv3x0p` at `fe17310e`. `8684839a` hung
  at boot (stack rounding in createInMemory, fixed). On the radio: heap
  free 76.7 KB in FM, 66 KB in M17 RX, 16.4 KB lowest during a Codec2
  encode; c2 enc stack peak 14668 of 16384. Codec2 recordings lost most
  frames (4-frame codec queue vs flash writes): now through a tap. UI or
  rtx silent 10 s -> traced, watchdog reset. Flash fe17310e awaits
  approval (radio runs the stack-fit diagnostic image without the tap).
- **Heap for Codec2 (2026-12-25):** `mduv3x0p` at `8684839a`. The resets
  were out-of-memory: Miosix rebooted on a full heap (`_sbrk_r`), then
  Codec2's assert; Codec2 encode needs ~51 KB (32 KB state, 16 KB stack,
  5 KB ADC) with 45 KB free in FM, 34 KB in M17 RX (M17 TX likely broke
  too). `df187939` logs _exit callers, `626023f2` malloc returns NULL,
  `8684839a` moves permanent stacks and buffers to CCM (~31 KB; CCM 58.2
  of 64 KB). Image built, flash awaits approval; then check `rtxctl
  memory` in FM and M17 and a Codec2 memo. Later: 8-bit framebuffer with
  images streamed to the display (saves 20 KB), assert file:line log.
- **Radio crashes (2026-12-25):** `mduv3x0p` at `b48766dc`. On the radio a
  UI recording (Enter, radio source) and `rtxctl rec start` reset it
  ("pin software", nothing logged); playback plus plugging USB froze it
  (battery pull). Found: the audio path table had no lock (`32e5b625`);
  a battery reading under 1 V counts as power off, and main() returning
  resets with no log (`65c9aea8` needs 100 ms of off readings). Added a
  trace kept in .noinit (`rtxctl crash` prints it: events, heartbeat,
  when each thread last ran) and a 16 s IWDG watchdog. Stop hint and #
  stop in Files: `7fbbd79c`. Image built, **flash awaits approval**; then
  repeat the UI recording and USB-plug tests and read `rtxctl crash`.
- **Before (2026-12-25):** `mduv3x0p` at `1c2f7595`
  (`recorder-fm-send`: WAV recordings sent in FM; next 4b USB sound
  card). Another session merged `matrix-rf` (docs) at `11c2997c`. Before:
  `6f15c2fd` (`recorder-fm-tx`: FM TX rec, own FM overs through the MCU,
  off by default, deviation unchecked). Before
  it `1446a279` (`macro-squelch`: Sql-/Sql+ on macro keys 7/8). Flash and low-power
  measurement approved by the user on 2026-12-25; the radio was not on
  USB, image built (`v0.2-2159-g1446a279`). Before that, at `a3d58bda`:
  `recorder-ui` (`7f3b6d22`), `tx-power-low` (`eaea50b0`: Min, 1, 5, 10,
  25 mW, estimates with Low pwr trim, needs a power meter on the radio),
  `feature-survey` (`a3d58bda`: `docs/feature-matrix.md` section 4).
  Next: 4 voice-recorder stage 2, 4b USB sound card, 4c noise squelch,
  5 pager-ook, 6 modem file transfer, 7 codeplug on the radio, 8
  on-radio help; then 13-20 from the survey (fm-signalling, dmr-extras,
  aprs-tnc, field-tools, scope-scan-extras, ui-safety, scripting,
  mesh-messaging); themes and games (breakout, pong, two-radio pong over
  a modem) last, as the user asked on 2026-12-25.

- **Next session (after 2026-12-24):** `mduv3x0p` at `837c169e`
  (voice-recorder core merged and flashed; then `36bd7e6d` dev-scripts). Plan with the
  task list: `~/.claude/plans/b4b524e9-798c-4bfb-ab4d-cb35b1a27ae8-drafts/plan-for-review.md`.
  Next: branch `recorder-ui` from `mduv3x0p` (worktree in
  `.claude/worktrees/`): the recorder screen (record, pause, play, send,
  time, level), Settings > Recorder menu over the existing setting ids,
  play/send from Files; then 4b USB sound card, 4c noise squelch, 5
  pager-ook, 6 modem file transfer, 7 codeplug on the radio, 8 on-radio
  help (help key combination on every screen and entry, Help menu with
  how-tos, voice prompts; texts from settings_help.c). Helpers, committed in `scripts/` (merge `36bd7e6d`):
  `devcontainer.sh <cmd>`, `build_all.sh <worktree> [step]` (14 targets
  + tests, logs in `<worktree>/build_logs/`), `emu_run.sh <worktree>
  <out> steps...` with `emu_drive.py` (steps `cli:`, `put:`, `shot`,
  `recget`, `@last`; out-dir inside the repo), `emu_tone.py`,
  `edit_replace.py`, `stage_hunks.py`, `stage_meson.py`. Rule (user):
  tools live in git, never in the /tmp scratchpad. Flash/TX only with
  approval; user signs off commits.

- **State (2026-12-24, late):** `mduv3x0p` at `ead6c73c` = everything
  below plus round 3d (`settings-candidates`, merge `d6883810`, scope on
  the shared squelch rule `4dade993`), `fix-settings-storage` (`09fb0eb8`),
  M11 stage 3 USB mass storage (`cd7d462c`, `CONFIG_USB_MSC` off), log and
  disk threads in the stack report, `voiceprompts.vpc` regenerated with
  `scripts/vpc_tool.py sync` (run it after every merge that appends
  strings). 14 targets build, 54/54 tests, 4 script test suites. Not
  flashed since `d3b647cb`.
- **Building:** only in the devcontainer
  (`ghcr.io/openrtx/openrtx-devcontainer`), never with the host's meson
  (it breaks the build dirs). Wrapper and integration script:
  scratchpad `integration/dk.sh`, `integration/build.sh <step>`, scratchpad
  `/tmp/claude-1000/s/505878828014/scratchpad` (lost on reboot: `dk.sh`
  runs `docker run --rm -v <repo>:<repo> -e HOME=/tmp <image> sh -c 'chmod
  o+x /root && setpriv --reuid=<uid> --regid=<gid> --clear-groups "$@"'`).
- **Agents running (started 2026-12-24), one worktree each under
  `.claude/worktrees/<branch>`, base `ead6c73c`, rules in scratchpad
  `agent-rules.md`, notes in `docs/progress/<branch>.md`:**
  `hostlink-completion` (0x70-0x74), `fast-backup`, `sstv-save`,
  `storage-to-fs`, `aprs-heap`, `file-browser`, `voice-recorder` (0x6A,
  event 0x4D), `m12-log-shift-txstatus`, `m13-m17-extras`,
  `clean-room-review-m2-m11` (only M1 had its review). Merge each onto
  `mduv3x0p` when it builds and its tests pass; then `vpc_tool.py sync`.
- **Sequential from now on (user, 2026-12-24):** one agent at a time to
  save tokens, MTP first. Merged since: `aprs-heap` (`0d682239`),
  `clean-room-review-m2-m11` (`34bd1c97`), `fast-backup` (`265bf59c`);
  `mduv3x0p` at `265bf59c`, 14 targets, 54/54. **Paused mid-work** (stopped,
  uncommitted files left in each worktree: check `git status` and the
  branch's `docs/progress/<branch>.md` before continuing), in this order
  after `mtp`: `m12-log-shift-txstatus` (7 commits, clean),
  `storage-to-fs` (16, 1 file), `m13-m17-extras` (8, 1), `sstv-save`
  (8, 1), `file-browser` (5, 4), `hostlink-completion` (3, 7),
  `voice-recorder` (2, 3).
- **Single session from now on (user, 2026-12-24, night):** no agents; one
  session finishes the paused branches itself, in the order above, rebasing
  each onto `mduv3x0p` first. Build scripts: scratchpad
  `integration/buildwt.sh` (any worktree, `W=<path>`). `mtp` merged
  (`e8246a93`), then `m12-log-shift-txstatus` (`41189757`, host link 0x66
  LOG, 0x67 SHIFT, event 0x4A; `rtxctl.py events`, `shift`); 14 targets,
  58/58.
- **New requests (user, 2026-12-24, night), queued after the paused
  branches:**
  - `file-browser`: also a text editor, an image viewer and screenshots.
  - Recorder: record any audio (RX and mic), codec chosen (AMBE or
    Codec2); play recordings back from the file browser.
  - USB Files (MTP) easier to find than Settings > Radio.
  - Menu reorganised so it makes sense.
  - Modem modes to send files between radios.
  - Channels and every setting stored as files; every codeplug field
    settable on the radio.
  - `file-browser` also creates files and folders.
  - New branch `tools`: calculator, simple ciphers (Caesar and the
    like), common utilities, unit conversion, and RF calculations (dBm
    and W, VSWR and return loss, wavelength and antenna length, path
    loss, LC resonance).
  - New branch `pager-ook` (user, 2026-12-24, night): receive and send
    POCSAG (512/1200/2400), decode fixed-code OOK remotes (PT2262,
    EV1527 and the like) and more such protocols, with more options.
    Ideas may come from the user's own project
    `~/Documents/Programming/projects/pager` (`docs/PROTOCOLS.md`). This
    radio has no OOK or packet engine: everything goes through the FM
    discriminator audio (OOK by FM quieting).
- **Merged since (single session):** `storage-to-fs` (`44bed573`),
  `m13-m17-extras` (`252e3a92`, host link 0x68, `rtxctl.py m17x`),
  `sstv-save` (`e2837b48`); 64/64 tests.
- **Merged since (single session, 2026-12-24):** `file-browser`
  (`1a63fe32`), `tools` (`f6b3227f`), `menu` (`20b745a1`), `config`
  (`bb2d7780`: settings.ini, channels/contacts/zones CSV, USB Files sync,
  host link CONFIG 0x69, Save Settings); 14 targets, 72/72 tests. The
  binary stores of `hostlink-completion` (0x70-0x74) are dropped; its
  settings table and CPS writes went into `config`, the rest stays parked.
  The file browser supports directory listings and sizes, file/folder
  creation (`<new file>` / `<new folder>`), rename/delete, text editing,
  and uncompressed BMP viewing (RGB555/RGB565, 24- or 32-bit; up to
  1024 px wide). Screenshots save to `/screens/scrNNNN.bmp`; MONI + F1
  (the side-function key) is the default shortcut. The image viewer scales
  to the display while preserving aspect ratio; 160 × 128 is native size.
  `config` was flashed to the radio with the user's approval
  (`openrtx_mduv3x0p_mod_wrap`): it boots and writes /config.
- **ui-tweaks** (`d13e46a6`): menu memory, Files text scroll page/line/
  smooth, FM Auto sql (noise peak + margin) and Sql step, Files rows
  `<new file>`/`<new folder>`. Radio RX noise read -92..-97 dBm UHF and
  -78..-93 dBm VHF, so the -110 dBm squelch default never closes; Auto sql
  is available pending radio verification; the user still reports the
  squelch remains open. An AT1846S signal-quality squelch is future work.
  14 targets, 72/72 tests.
- **voice-recorder** (core, no screen yet): /rec recordings; M17, DMR
  and DMR2 frames stored as received, never re-encoded; FM and mic in
  their own format (rec_fm_format, rec_memo_format: Codec2, AMBE+2, WAV
  PCM, WAV mu-law); manual recording with pause, auto record by direction
  and mode; playback to the speaker; sending a .c2 (M17, DMR2) or .amb
  (DMR) straight into the stream, no mic and no encoder. Host link 0x6A,
  event 0x4D, `rtxctl rec`. Emulator: Codec2 and WAV FM recording, pause,
  playback, M17 send (unpaced there). Not tested: mic memos (no emulator
  mic), DMR at run time, send timing on air (TX needs approval).
  Next: the recorder screen, Settings > Recorder menu, play/send from
  Files; stage 2 own FM TX through the MCU.
- **USB file access (user, 2026-12-24):** the PC must reach the whole
  littlefs volume (codeplug, logs, everything), over **MTP**. The USB disk
  mode (a separate FAT disk inside littlefs) was not what was meant: reverted
  on `mduv3x0p` (`6a4b4d52`, code kept on `m11-littlefs`). Branch `mtp`
  (worktree `.claude/worktrees/mtp`, base `6a4b4d52`) builds it.
- **Rule change (user, 2026-12-24):** values may be looked up in the
  reference projects while implementing, never their code
  (`docs/references.md`).

- **Current state (2026-12-24, end of session):** `mduv3x0p` `55f4fa06` =
  M1-M11 stage 2 (no mass storage), M4+M5, M6/M9 settings, squelch fix.
  Flashed to the radio as `openrtx_mduv3x0p_mod` at the user's request.
  Settings reset to defaults on this first boot (struct grew). Voice prompts
  not regenerated (spoken prompts may be wrong). File system: not formatted,
  Then `d3b647cb` (rtx thread stack 512 B → 2 kB: switching to OOK
  overflowed it and restarted the radio) flashed; OOK to be retested.
  **The radio's file system was formatted at the user's request, without
  a backup**: the TYT codeplug is gone, calibration (security registers)
  kept, channels come from `/cps/` (empty). Next: the steps under
  "Stopped for the usage limit" below.

- **State (2026-12-23, evening):** M1 flashed on the radio
  (`v0.2-1649-gff34c2dd`). **The radio restarts about once a minute**, idle
  in FM, with or without USB traffic (kernel log: 22:35:38, 22:36:47,
  22:37:40, 22:38:49, 22:39:49, 22:40:49; "lowest free heap since boot"
  back to its boot value each time). The emulator runs 150 s without it.
  Not yet known whether `5f2c3037` (before this branch) does it too. The
  full backup cannot finish (fails after 20-50 s) until this is fixed.
- **Found (crash log on the radio):** the restart was a stack overflow of
  the **UI thread** (2 KB): pc in `gfx_setPixel`. Its deepest path,
  measured with `-fstack-usage` and the call graph from the disassembly,
  was 2032 B: `ui_threadFunc` held a 552 B `rtxStatus_t`, and
  `_ui_drawMainVFO`/`MEM` another, under `_ui_drawModeInfo`'s own.
  Fixed in `872866a9` and `269f7939` (now 1312 B), flashed as
  `v0.4.5-167-g269f7939`. The CCM record and RCC_CSR survive the TYT
  bootloader.
- **DFU entry works on the radio** (`rtxctl.py dfu` gives 0483:df11; it
  stays there until flashed).
- **Open, stacks:** the rtx thread has 512 B. On paper, from direct calls
  only: FM 504 B, M17 752 B, APRS 1532 B, YSF 792 B, before an exception
  frame. These are not measured yet; a host link report of each thread's
  lowest free stack is the next step before changing sizes. The method is
  in "Stack analysis" below.
- **Fix verified on the radio:** `v0.4.5-167-g269f7939` ran 6 min with no
  restart (it restarted about once a minute before).
- **Stack report** (`aeb580b3`..`3d93b7ab`, `rtxctl.py stacks`): built, not
  yet on the radio. Spec: `docs/specs/diagnostics.md`.
- **M1 clean-room review** done by a separate session (branch
  `m1-clean-room-review`, `docs/reviews/m1-clean-room.md`): nothing copied;
  wording and citation fixes applied in the docs.
- **Parallel work in worktrees** (branches, to merge after review):
  `m11-littlefs` (littlefs, logs, file commands from host link 0x40; Linux
  only), `m2-review-fixes`, `m3-signal-dcs`. Each keeps its notes in
  `docs/progress/<branch>.md`.
- **Integration plan (user, 2026-12-23):** local branches only, no push, no
  PRs. Each milestone is its own branch from `mduv3x0p-features`; when they
  are done an integration agent merges them onto `mduv3x0p` in this order,
  building all targets and running the tests after each, and stops at the
  first failure: `mduv3x0p-features`, `m2-review-fixes`, `m3-signal-dcs`,
  `m4-scan`, `m5-dual-watch`, `m6-scope-foxhunt`, `m7-stock-rx-tap`,
  `m8-hrc6000`, `m9-digital-on-stock`, `m10-sstv-rx`, `m11-littlefs`,
  `m12-log-shift-txstatus`, `m13-m17-extras`. Started: M2, M3, M7, M8, M11.
  Waiting: M4 (M3), M5 (M4), M6 (M3), M9 (M8), M10 (M7), M12 and M13
  (M11). M14 D-STAR waits for the vocoder import approval.
- **Merging (user, 2026-12-24):** every branch is merged onto `mduv3x0p`
  as soon as it works (builds, tests pass), not all at the end. Worktree
  `.claude/worktrees/integration`. First round: `mduv3x0p-features`, M2,
  M2b, M3 (+ host link renumber to 0x0C/0x0D), M7, M8. Host link codes per
  feature: MDUV380_HOSTLINK.md 3.3a; the user wants every feature fully
  reachable over the host link. **Queued after the merges:** a host link
  completion branch for the existing stores (settings 0x70, channels 0x71,
  contacts 0x72, zones 0x73, VFO 0x74). Also after round 1: one shared
  squelch helper for `OpMode_FM` (M3's dBm rule) and the SSTV OpMode, which
  carries its own copy.
- **Merge round 1 done (2026-12-24):** `mduv3x0p` at `0cf83568` = features,
  M2, M2b, M3 + renumber `bfb0cbcd`, M7, M8, M10 (`f68a934b`); every
  target and test passes after each step. Known: the M3 merge `05293a7e`
  alone has two 0x0B case labels (fixed by the next commit; `git bisect
  skip` it). `audio_MDx.cpp` SOURCE_RTX chain: FMCOPY, then I2S tap, then
  ADC (M9 to check). Logs: scratchpad `integration/logs/`. M10's
  squelch-speaker commits merged as `dbfad516` (all targets, 40/40 tests).
- **To resume after a stop (usage limit, closed session), 2026-12-24:**
  every branch is in its own worktree under `.claude/worktrees/`
  (`git worktree list`), and each one's `docs/progress/<branch>.md` says
  Done / In progress / Next step. For each unfinished branch: open its
  worktree, look at `git status` (uncommitted work is the step in
  progress), read its progress file, and continue from "Next step" under
  the rules in "How to implement a milestone" below. When a branch is
  done and its builds pass, merge it onto `mduv3x0p` in
  `.claude/worktrees/integration` with
  `scratchpad/integration/build.sh <step>` (all 13 targets, meson test,
  rtxctl and size tests; logs in `scratchpad/integration/logs/<step>/`;
  scratchpad = `/tmp/claude-1000/s/129408056033/scratchpad`, may be
  cleared on reboot: the script is short, rewrite it from its log if
  needed). Open at the last stop (11:00), work resumed 2026-12-24:

  | Branch | Worktree | Was doing |
  |---|---|---|
  | `m4-scan` | `m4-scan` | done `4c387539`: skip (32 slots in settings, backend to fs later), priority channel, Scan PTT start/stay, guard and listen times as settings, host link 0x60/0x46 mask 0x20; commits after `a2d2d94f` rewritten |
  | `m5-dual-watch` | `m5-dual-watch` | done `1fae7f43`, contains `m4-scan` (merge `dd62c8a4`); dual watch pauses during a scan, uses the scan listen times; merge round 3c (M4 + M5 in one merge) |
  | `m6-scope-foxhunt` | `m6-scope-foxhunt` | round 2 done `b79b266f`: every scope/fox choice a setting (band wrap, settle 250-2000 us, first reading, peak decay, bar top, beep volume, top level, beep period), Settings > Scope & Fox, `CONFIG_BEEP_VOLUME`; merge round 3a; no open questions |
  | `m9-digital-on-stock` | `m9-digital-on-stock` | settings round done `bba546bf`: deviation per mode (M17/YSF/DMR, variants on keys 1-5), Dbg Modem Path (mod + chip flags), RX/TX inversion, RX gain, idle symbols, dibit map, IRQ timeout; merge round 3b |
  | `fix-squelch-helper` | `fix-squelch-helper` | done `f5b37410`: shared squelch rule; SSTV speaker used the stale 0-15 level (~-110 dBm) on CONFIG_RSSI_CAL targets; in merge round 2 |
  | `m11-littlefs` | `agent-ad80d16250431b3e7` | stage 2 done `cba13181`; waits for its merge |

  | `settings-candidates` | `settings-candidates` | done `abb4e3c8`: 9 settings (FM/DMR mic gain, squelch hysteresis, DMR/POCSAG TX shift, DCS tail, S9 scale, YSF preamble, long press), audit in `docs/specs/settings-candidates.md`; merge round 3d, then M11 as 3e |

  Queued, not started: host link
  completion 0x70-0x74, SSTV picture save to fs (after M11), all storage
  to the fs (after M11), APRS decoder state from CCM to the heap, M12, M13.
- **Merge round 2 done (2026-12-24):** `mduv3x0p` at `f0dec118` = round 1,
  squelch fix, M6 (`320503ea`), M9 (`cf0ecbd8`), FM copy router fix
  `f0dec118` (non-8 kHz to the I2S tap). 13 targets, 44/44 tests, and the
  stock image with the chip flags on (`CONFIG_M17_CHIP`, `CONFIG_YSF_CHIP`)
  build. Logs: scratchpad `integration/logs/r2-*/`. M6 and M9 settings
  follow-ups go into round 3. **Check at every merge:** `sizeof(settings_t)`
  against each target's settings storage (M5 found the emulator's 512 B
  partition overflowed; fixed on `m5-dual-watch` `5020c46d`).
- **Merge round 3a done (2026-12-24):** `mduv3x0p` at `ab21092b` = round 2
  + features docs + M6 settings (`b79b266f`); 44/44, all targets.
  `sizeof(settings_t)` 482 B (probe: scratchpad `integration/size.sh`):
  emulator partition 512 B (30 B left; M4/M5 enlarge it), MDx 226 blocks
  per sector. **Pre-existing bugs found on other targets (already at
  `5f2c3037`, 471 B):** CS7000 never saves settings (eeep records < 255 B,
  `eeep.c:232/260`; the write error is ignored, `nvmem_CS7000.c:173`);
  Mod17 writes past sector 11 after 267 saves (`nvmem_Mod17.c:155` wraps
  at 2047, not at the sector's block count). Fix branch `fix-settings-storage` (`08e5e45a..bbef4c0e`, 46/46): eeep multi-record objects for CS7000, Mod17 block count from sizeof, BUILD_ASSERT size checks; left: one Mod17 packed-member warning (fix in its progress file), formatter.
- **Merge rounds 3b, 3c (2026-12-24):** 3b M9 settings `af9193d8` OK; 3c
  M4+M5 `8a59ba95` broke 7 targets without CONFIG_SCAN (`ui_scan.c` used
  `state.scanReport`); fixed on `m5-dual-watch` `95a02427`, re-merge then
  3d (settings-candidates), 3e (M11). settings_t 674 B. Watch for
  `_reservedN` name clashes in settings.h between branches.
- **Stopped for the usage limit (2026-12-24, evening).** To resume:
  1. Done: `mduv3x0p` at `b2931acc` builds every target, 46/46 tests,
     settings_t 674 B.
  2. Round 3d: `settings-candidates` `abb4e3c8`. Rename its `_reserved6`
     (e.g. `_reserved12`); `sqlHyst:2` needs its own rtxStatus byte (M4's
     `rxActivity` took the spare bit); make `OpMode_Scope::listen()`
     (`OpMode_Scope.cpp:176-187`, old ±1 dB copy) call `rtx_squelchUpdate()`.
  3. Done 2026-12-24: M11 stage 2 (`cba13181`) merged as `55f4fa06`;
     only linux (51/51), mduv3x0p, _mod, md3x0, mod17 built: build the
     other targets first. Still to do from the 3e list: regenerate `voiceprompts.vpc`, add the log
     thread to STACKS, reconcile `nvmem_linux.c` (settings 1536 B + flash
     area 1), keep the CONFIG_FLASH_FS stack sizes.
  4. `m11-littlefs` (tip `fdda4818`, mass storage half done: spec, `core/msc.c`,
     USB disk driver not yet called; next: menu entry, stack, flag off,
     per-commit check) and `fix-settings-storage`: continue from
     each one's progress file "Next step", then merge.
  5. Queued: host link completion 0x70-0x74, SSTV picture save to the fs,
     all storage to the fs (incl. the TYT user DB), APRS state CCM to the heap,
     M12, M13. Rule: an undecided choice becomes a setting.
  6. Queued (user, 2026-12-24): a simple file browser on the radio, as a
     menu screen to list directories, show sizes, delete and rename. Also
     a faster backup (pyserial timeout, larger reads; 16 MB --verify takes
     about an hour now), and measuring the rtx stack with `rtxctl.py stacks`.
- **Thread status (2026-12-23 23:55, session near its usage limit):** each
  branch has its own notes in `docs/progress/<branch>.md`; worktrees are in
  `.claude/worktrees/agent-*` (`git worktree list`).

  | Branch | Base | State |
  |---|---|---|
  | `m1-clean-room-review` | `6de2c449` | done; findings applied in `e9e033ea` |
  | `m2-review-fixes` | `6de2c449` | done, 9 fixes; 8 radio checks |
  | `m2b-messenger-fixes` | `m2-review-fixes` | done (messenger settings, smsTxRequest race, RTTY sequence owner, CW sync dropout, POCSAG baud); radio checks in its progress file |
  | `m3-signal-dcs` | `6de2c449` | done: dBm squelch, per-band RSSI offsets, tone tail, DCS LED fix; **host link clash**: its SET_RSSI_CAL 0x0B and SET_SQUELCH 0x0C collide with STACKS 0x0B on `mduv3x0p-features`, renumber to 0x0C and 0x0D (radio, rtxctl.py, MDUV380_HOSTLINK.md) when merging; 5 radio checks, 6 questions |
  | `m7-stock-rx-tap` | `e9e033ea` | done; stock image over budget (APRS decoder state in CCM: move to heap, own branch after M2b) |
  | `m8-hrc6000` | `e9e033ea` | done to radio checks (tip `33cc82dc`): start/stop sequences from RF `docs/spec` 10.3/10.4/10.6, flags off; sessions end in our FM RX set-up; 11 radio checks |
| `m9-digital-on-stock` | `m8-hrc6000` | started 2026-12-24 (worktree `.claude/worktrees/m9-digital-on-stock`) |
  | `m10-sstv-rx` | `m7-stock-rx-tap` | done on the host (tip `90317e6b`): decode, speaker setting (follows the squelch), host link 0x64/event 0x49, PNG save from rtxctl, saver hook `sstvRx_setSink()`; stack 1 KB (ARM ~250 B, emulator 487 B); in merge round 1. **Queued after M11:** save pictures to the fs (BMP, `/sstv/<date>_<time>_<mode>.bmp`) |
  | `m4-scan` | `m3-signal-dcs` | done on the host (tip `a2d2d94f`): scan engine (CONFIG_SCAN), VFO/MEM scan, nuisance delete, `rxActivity` flag; +2.9 KB flash, +360 B CCM; 7 questions, 5 radio checks |
| `m5-dual-watch` | `m4-scan` | started 2026-12-24 (worktree `.claude/worktrees/m5-dual-watch`) |
| `m6-scope-foxhunt` | `m3-signal-dcs` | started 2026-12-24 (worktree `.claude/worktrees/m6-scope-foxhunt`) |
| `m11-littlefs` | `6de2c449` | stage 2 done `cba13181`, all 31 commits bisectable: log thread (3 KB stack), log settings, 16 MiB emulator volume, codeplug in files (`/cps/`), `rtxctl migrate` gated on a fresh verified backup + `--yes`, FS_UNMOUNT before raw writes; never formats at boot (no volume = TYT codeplug as before); calibration is in the security registers. Merge after M4/M5: regenerate `voiceprompts.vpc`, add the log thread to `rtxctl stacks`. Next: the PC's access to the volume (MTP, branch `mtp`). Inbox in RAM while mounted until storage-on-fs |

  **Queued after M11 (user, 2026-12-24):** move all storage to the file
  system: settings, the message inboxes (today at SPI flash 0xF00000),
  logs, contacts and every other store, so that nothing writes raw flash
  outside littlefs. Own branch from `m11-littlefs`; needs its own spec
  first (`docs/specs/storage-on-fs.md`), with the migration of existing
  data and the backup gate M11 uses.

  Not started: M12 and M13 (after M11), the integration merge onto `mduv3x0p`.
  To resume a thread: check out its branch in its worktree, read its
  progress file, continue from "next step".
- **Radio backup:** `rtxctl.py backup --verify` into
  `../mduv390-backups/2026-12-23-b` started 23:19; check that directory's
  manifest. If it is incomplete, run it again (needs the radio connected).
- **Next step:** the full backup, then flash the stack report and
  measure the rtx thread (512 B) in FM, DMR, M17 and APRS.
  `git stash pop` the CW fix (`stash@{0}`, "WIP review fix: CW Hell/DTMF
  carrier keying") when M2 starts.
- **How to implement a milestone:** read its spec in `docs/specs/`, the
  facts in `docs/hardware-facts.md` and the rules in `docs/references.md`.
  Do **not** open the reference repos in an implementation session; a
  separate review session compares the result with them.
- **Build check per commit:** in the devcontainer image
  (`ghcr.io/openrtx/openrtx-devcontainer`), build `openrtx_mduv3x0p` and
  `openrtx_mduv3x0p_mod` (cross_cm4.txt) and `openrtx_linux`, then
  `meson test`, `python3 scripts/test_rtxctl.py`,
  `python3 scripts/test_size_report.py`, and `scripts/size_report.py` on
  both images against the baseline. Only build the Linux targets in the
  Linux build dir: a plain `meson compile` there also tries the ARM targets
  with the host compiler.
- **Formatter:** `scripts/clang_format.sh` also rewrites seven files that
  are not on its exclusion list (`dcs.c/.h`, `dmr_codec.c`,
  `dmr_UV3x0.cpp`, `SmsPacket.hpp`, `sms_history.h`, MD-UV3x0
  `hwconfig.h`), collapsing aligned columns: revert those, keep only the
  changes to the files of the commit. Fixing their input belongs in its own
  formatting commit.
- **Emulator end to end:** run it as `sleep infinity | openrtx_linux`
  (its shell quits at end of input), with `XDG_STATE_HOME` set to a
  scratch directory so that its NVM file is not the user's.
- **On-radio checks:** none done in this work; every item marked
  "radio: pending" needs a check on the MD-UV390 Plus 10 W. Flashing and
  transmitting need the user's explicit approval each time.

## Stack analysis
Build with a copy of `cross_cm4.txt` that has `'-fstack-usage',` as the
first element of `c_args` and `cpp_args` (passing `-Dc_args` drops the CPU
flags). Then combine the `.su` frames with the direct calls of
`arm-miosix-eabi-objdump -d -C`, and take the deepest path from a thread's
entry function. Virtual calls (the OpMode `update()`s) are not followed:
add their depth by hand.

## Open questions

Most important first; the same list closes the plan review.

1. ~~Approve the revised plan~~: approved 2026-12-23; M1 started.
2. Is SPI flash 0xF00000-0xF3FFFF free on your radio, i.e. does the TYT
   CSV user-ID database stop below it? (The inbox writes there today.)
3. ~~File system~~: littlefs over the whole SPI flash, the TYT codeplug
   migrated into files (decided 2026-12-23). The PC sees the whole volume
   over USB as an MTP device (decided 2026-12-24, `docs/specs/mtp.md`); the
   FAT disk image design was reverted.
4. May the DCS code written while reading RadioFoundry's driver stay after a
   clean-room review, or should it be rewritten from the spec now?
5. Vocoder libraries: import mbelib-neo's AMBE 3600x2400 (D-STAR) and IMBE
   (P25) decoders (GPL-2.0-or-later, a library reuse)?
6. AES-256: build it at all (separate build, off by default)? Which AES
   implementation and licence?
7. Key bindings for scan, A/B and the scope (the macro keys 1-9 are taken).
8. Do you have a stock (unmodified) Plus 10 W to test M7-M9, or should the
   stock build be tested on your modded radio?
9. Which image was flashed when only FM and M17 showed, and does the squelch
   stay open from a fresh boot in FM or only after another mode?

## Phases

### 0. Plan and progress files
- [x] docs: add the work plan and this file

### 1. Repository hygiene
- [x] remove the `.bisect_wt` gitlink and `.bisect_run.sh`
- [x] fix the misplaced `sendAudio()` doc comment

### 2. Mode cycle
- [x] table of enabled modes for the macro key 5 cycle (no unit test: the table lives in ui.c, which tests do not link)

### 3. FM squelch
- [x] restore the AT1846S FM registers that the digital modes change
  (0x33, 0x41-0x44: FM kept the deviation and gains of M17, YSF and the
  data modes); radio: pending
- No other cause of an always-open squelch found in the code: the FM
  squelch path is master's. Check on a radio flashed with this branch,
  reading RSSI with `scripts/rtxctl.py status`.

### 4. Bug sweep
- [x] review of `master..5f2c3037` (code-review, medium); findings below,
  each verified then fixed in its own commit
- [x] Plus: APC interpolation above 5 W runs 0..5 instead of 0..1
  (`8086a217`); radio: pending
- [x] custom TX power written right-aligned into `DHR12L1` (`584f83e9`);
  radio: pending
- [x] CW: Hell and DTMF sent with no RF under carrier keying (fix in
  `stash@{0}`)
- [x] host link: 42 DMR bursts overrun the 500-byte packet buffer
- [x] ui: FM tones taken from DMR data after the mode cycle (shared union)
- [x] rtx: data modes keep transmitting after txDisable (safety)
- [x] core: a messenger TX request lost by a second sync
- [x] core: DMR RX group read by the rtx thread while the UI rewrites it
- [x] core: settings flash erase stalls the CPU during RX
- [x] drivers: AT1846S FM registers after digital modes (`53cbf996`)
- [x] ui: an RTTY message changes the RTTY settings for good
- [x] (all fixed in M2, `2fd01bd5`..`462d0ad4`, see docs/progress/m2-review-fixes.md) protocols: inbox at 0xF00000 of the SPI flash may overlap the TYT
  contact database; needs the vendor flash layout

### M1. Backup, recovery, size report
- [x] drivers: MDx NVM table lists security register 3 and the settings
  sector, read only (`cb782c12`)
- [x] core: little-endian helpers moved to `utils.h` (`6128a6f7`)
- [x] core: NVM commands of the host link, `core/hostlink_nvm.c`, test
  `Host Link NVM Test` (`9fe0df40`)
- [x] scripts: rtxctl runs on Python < 3.12 (`dea7c6e2`, an old bug)
- [x] core: memory command, heap size / free / lowest free (`afc8da5a`)
- [x] scripts: `rtxctl.py nvm / backup / restore / memory`, tests against
  a fake NOR flash (`856b7c33`)
- [x] scripts: `size_report.py`, tests, baseline of both Plus images
  (`5c4d3614`)
- [x] emulator end to end: memory, nvm, backup --verify, restore with and
  without --yes, second backup equal
- [x] docs: `MDUV380_HOSTLINK.md` 2.11-2.12 and 3.3, hardware facts 2
- [x] radio: flashed `v0.2-1649-gff34c2dd` with `radio_tool` (approved);
  `ping`, `nvm` (5 areas as expected), `memory`: peak heap 23 040 B in FM,
  64 000 B after DMR (DMR ≈ 41 KB)
- [ ] radio: the original restart and backup timeout are still pending
  verification; the fast-backup fix now removes the PC-side 50 ms timeout
- [x] host link reads about 10 kB/s: a 16 MB backup takes about 27 min.
  The PC side (pyserial read timeout of 50 ms per read) is the first
  suspect
- [x] scripts: pipelined NVM reads and writes, streaming CRC and SLIP
  decoding, faster USB writes (`f1e55438`)
- [ ] radio: run `backup --verify` with the fast-backup script and then
  with the flashed firmware; restore only with explicit approval
- [x] drivers: the 5 W `openrtx_mduv3x0` did not build since `584f83e9`
  (APC constants inside the Plus `#ifdef`): `fixup!` commit `cdcd6ff8`,
  to squash
- [x] DFU entry: `13f11e9f`, `77feed96`, `a8bdb380`, spec
  `docs/specs/dfu-entry.md`; radio: pending
- [x] crash log: `41e2f2a6` (kernel hook), `3b845775` (STM32F4 record in
  `.noinit`), `8bcfc3d4`, `bce54bea`, `cf513d02`; radio: pending (does the
  TYT bootloader keep the CCM and the reset flags?)
- [x] clean-room review in a separate session (`m1-clean-room-review`): compare M1 with the
  references that back up radios (the DB2OE fork's qRTX backup, OpenGD77's
  CPS backup protocol) and rewrite anything too close. No reference was
  opened while writing M1.

### 5-8 (first plan)

Superseded by the milestones M1-M14 of the revised plan; DCS (phase 5) is
done and continues as M3 (review, air test).

### 5. DCS
- [x] core: DCS code table and codeword (`38ebe9ab`), test `DCS Test`
- [x] core/ui: tone type in channel and rtxStatus, picker, display, voice
  prompts (`2c0442fe`)
- [x] drivers: AT1846S DCS encode and decode, `CONFIG_DCS` on MD-UV3x0;
  radio: pending
- [x] drivers: TYT codeplug DCS read and write
- [ ] later: DCS turn-off code (RadioFoundry `at1846s_tx_tail()`), and a
  separate RX tone in the channel editor

### 6. Channel scan
- [x] core scan engine, ui (M4)

### 7. Dual watch / A-B VFO
- [x] VFO B, A/B key, dual watch on the scan engine (M5)

### 8. D-STAR
- [ ] see MDUV380_MODE_PLAN.md section 1
