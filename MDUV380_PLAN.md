<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# MD-UV390 feature plan (single session, one branch at a time, simple first)

Order from 2026-12-25: 4-8, then 13-20 from the survey, themes and
games last.

## Now
- flashed 660326fc (everything below dmr-extras); host link, USB sound card, WAV and
  Codec2 memos checked on the radio
- waiting: radio checks: noise squelch (Settings > FM > Sql type / Noise
  sql) on a weak and a noisy signal, APRS station list, GPX log outdoors,
  tone search, hold # for help, scope keys 2/5, F1, GPS formats
- waiting, needs TX approval: TOT pre-alert, timer ends TX, PTT toggle,
  APRS digipeater
- waiting: measure the low power levels (dummy load + meter, your hands)
- agents: 6 modem file transfer, companion app (web + native), 16 kHz
  audio rate
- needs TX approval: OOK preset send, KISS TX, DMR alias/call alert/radio
  check/emergency, mesh relay/ACK/send
- open: speaker playback in RX (the loop is held by the recording stream),
  OOK preset frequency column, received pages to a file
- next: 6 modem file transfer
- audio-formats (after audio-rate): a WAV sample format setting for
  recordings, independent of the rate: 16-bit PCM (now), 8-bit mu-law
  (G.711, WAV format 7: half the size, ~voice quality of 13-bit), 4-bit
  IMA ADPCM (WAV format 0x11: a quarter of the size, blocks of 256/512
  bytes); playback reads all three. 16 kHz + 8-bit or ADPCM costs no more
  flash than 8 kHz 16-bit. Files only: the USB sound card stays 16-bit
  PCM at 48 kHz (bandwidth is no issue there). Unit tests: encode/decode round trip, WAV
  headers; check that PC players (aplay, Audacity) open the files.

## Done (merged onto mduv3x0p)
- dmr-extras (8ec70a11, 14): talker alias RX/TX, call alert, radio check,
  emergency, CC finder (layouts unverified on air)
- kiss-tnc (660326fc): KISS over the host link, rtxctl kiss (pty, TCP 8001)
- usb-names (b47744db): USB shows "OpenRTX MD-UV380 Plus"
- remote-ptt (554a6534): FM takes the PC's PTT, rtxctl ptt/bandwidth;
  USB TX PTT and Auto tested on PMR1, 1 mW (2026-12-25)
- codeplug-edit (980faa37, 7): channels, contacts, zones edited on the
  radio; open: M17 fields, RX group/scan list contents, zone side B
- pager-ook (9e1f4e3a, 5): OOK presets in /ook/presets.csv, POCSAG RIC
  filter and received pages list
- themes (fec9623b, 11): Default, Dark, Light, Night, Mono, Custom
- usb-vox (fe9ae9cd): Settings > FM > USB sound and USB TX Off/PTT/Auto
- usb-playback (4f922e71, 4b stage 2): PC to radio stream (UAC1 OUT,
  "Radio Transmitter" terminal), FM TX sends it when usb_sound_tx is on
- usb-yield (7c4de371): the USB sound card gives the audio path to a
  recording, memo, playback or send; the PC hears silence meanwhile
- usb-reconnect (3da0b941, 4b): the sound card shows after boot (USB
  starts before the settings), changes reconnect live; a bus reset no
  longer leaves the serial endpoint jammed (20/20 cycles)
- gpx-bert (7dfe3940): GPX track log, /gpx/YYYYMMDD.gpx (M17 BERT existed)
- noise-squelch (0dfe279c, 4c): squelch on AT1846S noise, RSSI or both;
  values from Phantom-OpenGD77, verify on radio
- aprs-tnc (a66dd831, 15): station list with distance/bearing, digipeater
  (off by default); open: KISS over USB, Mic-E
- fm-signalling (67436960, 13): CTCSS tone search, TX timer pre-alert and
  "timer ends TX", PTT toggle; open: DCS search, roger beep, 5-tone, MDC
- radio-help (c6bb18bb, 8): hold # on a settings entry for its help,
  Menu > Help key map; open: scope/recorder entries, read aloud
- usb-sound stage 1 (01476dd6, 4b): composite serial port + UAC1 48 kHz
  mono recording of the radio or the mic, setting `storage.usb_sound`;
  settings test catches a setter falling into the next case
- scope-scan (2f4588ef, 17): span presets (key 5), re-centre on the
  strongest (key 2), `scope_peaks_off`; open: listen on capture, scan lists
- ui-safety (051947d9, 18): battery trim, build date on Info, Settings >
  Bootloader; open: volume lock, PIN, blackout, canned messages
- assert-log (953c035e): a failed assert() logs file:line in `rtxctl crash`
- key-assign (27ef71d1, 12b): side button F1 short/long actions,
  Settings > Accessibility, `ui.key_f1`, `ui.key_f1_long`
- usb-txfe (b77b8c75): USB TX FIFO empty interrupt storm on an unread
  port fixed: it froze all threads (Codec2 memos lost seconds)
- flash-leave: build_flash_mduv3x0.sh leaves DFU itself after flashing
- rtxctl-script (39ee61d8, 19): `rtxctl.py run FILE`, DELAY/LOOP/IF
- dma-flags (5d20aa73): DMA interrupt flags of streams 1, 3, 5, 7
- stack-fit (7a1f5f18): boot hang after ccm-buffers fixed; Codec2 frames
  through a tap; UI/rtx stall -> traced watchdog reset
- ccm-buffers (8d728cd5): permanent stacks and buffers in CCM, +31 KB heap
- oom-null, exit-log: heap exhaustion returns NULL; exits logged
- crash-diag (ec2a2303): trace kept across resets (`rtxctl crash`), lock
  on the audio path table, power off needs 100 ms of off readings,
  16 s watchdog
- recorder-stop (e8d0bbe0): "# stop" / "Enter stop" on the Recorder
  screen, # stops a playback in Files
- recorder-fm-send (f7538b13): Recorder `5` / Files Send works in FM for
  WAV recordings (through the MCU to the line input; tone tail after);
  .c2/.amb in FM refused for now. Send ring now allocated per send.
  Emulator: the sent audio equals the file sample for sample
- matrix-rf (0c28e792): RadioFoundry's feature list checked, new
  candidates and IP over DMR in feature-matrix.md section 5; no web/TCP
- recorder-fm-tx (5b239cd7): Settings > Recorder > FM TX rec: FM TX
  goes mic -> MCU (audio loop, 8 kHz filtered, 48 kHz out) -> HR_C6000
  line input, and own FM overs are recorded (WAV; WAV ulaw if the FM
  format is a codec). Off by default; deviation to check on the radio
  (TX: your approval). The WAV capture now runs on the same loop.
  Emulator: TX audio in /tmp/tx.raw, emu:ptt step
- macro-squelch (1f71b729): quick menu keys 7/8 "Sql-"/"Sql+" on the
  MD-UV3x0 (no brightness keys there), held = Auto squelch, "SQL
  auto..." while it listens; Up/Down still step it; rtxctl config set
  works on a new file system
- feature-survey (45ccd435): every reference re-read (OpenGD77 forks,
  RadioFoundry, UV-K5 firmwares, MDC1200, deinvert, MeshCore, Bruce,
  your pager project); 60+ missing features in docs/feature-matrix.md
  section 4, grouped into items 13-20 below
- tx-power-low (960db7df): Min, 1, 5, 10, 25 mW levels, listed lowest
  first (Min first in the macro and Settings > Radio); Min = power
  control 0 (PA unbiased); the four mW levels are estimates (fractions of
  the 50 mW APC) with Settings > Radio > TX & shift > Low pwr trim
  (-8..+8). Needs a dummy load + power meter on the radio (TX: your
  approval). 14 targets, 74 tests
- recorder-ui (32b11f28): Recorder screen in the main menu (Enter rec/
  stop, * pause, # play, 0 Mic/Radio, 5 send with confirm, Up/Down
  recording, time, time left); Settings > Recorder drawn from setting ids
  (reusable); Files: Play / Send (TX) on recordings. Fixed: WAV files
  never played (header read too short); RX stops play ended playback at
  once with an open squelch, now only a new signal does. Emulator has a
  microphone now (/tmp/mic.raw). 14 targets, 74 tests; emulator only.
  Not done: level bar; FM TX rec (stage 2)
- voice-recorder core (0e89c04d): M17/DMR frames as received, FM/mic in
  Codec2/AMBE+2/WAV, playback, encoded send, host link; flashed 2026-12-24
- mtp, m12-log-shift-txstatus, storage-to-fs, m13-m17-extras, sstv-save
- file-browser (2d17602d): editor, BMP viewer, new file/folder, screenshots
- tools (2d41dd46): calculator, ciphers, 16 RF calculations, 10 unit
  conversions
- menu (1a35f8c7): Settings > Radio in sections; USB Files in the main menu
- config (6d095c7f): /config/settings.ini with comments as detailed as the
  LCD; channels.csv, contacts.csv, zones.csv and README.txt; exported
  before USB Files, changed files applied when it ends; csv_merge mirror
  or merge; host link reload/export/import; Save Settings grey "Done".
  Flashed to the radio 2026-12-24 (with your approval): boots, writes
  /config, host link works. Not done: export at first start
- ui-tweaks (52a684dd): menus remember each level's entry (Display >
  Menu memory); Files viewer Text scroll Page/Line/Smooth; FM > Auto sql
  (1 s listen, noise peak + Auto margin 3/6/10 dB) and Sql step 1/3/6 dB;
  Files <new file> and <new folder> rows, no submenu. 14 targets, 72
  tests. Radio noise -92..-97 dBm UHF, -78..-93 VHF: the -110 default
  never closes, Auto sql fixes it (needs a flash, only if you ask)

## Next
4. voice-recorder stage 2: own FM TX through the MCU (FM TX rec),
   sending a recording in FM; sending a WAV in M17/DMR (encode on the fly)
4a. sfr: parrot repeater on the recorder (record an over, send it
   back; unattended TX needs your approval)
4b. USB sound card: USB Audio Class 1 next to the serial port; capture =
   RF RX or the mic (one at a time), playback = speaker in RX, the
   transmitter while PTT is held; for fldigi, WSJT-X, Direwolf
4c. AT1846S noise squelch, once the datasheet values are found
5. pager-ook: POCSAG RX, OOK remotes (PT2262/EV1527), more protocols
6. modem modes for file transfer between radios; zone/channel share
   as a CSV file over it
6b. ip-over-dmr: (1) PC TUN script over the host link, (2) confirmed
   data + rate 3/4 and 1, (3) USB network card mode (NCM, ARP, DHCP,
   UDP host link; no TCP, no web), (4) compressed UDP/IP headers
7. every codeplug field editable on the radio

8. on-radio help system, so nothing needs the docs:
   - a help key combination (e.g. MONI+#) on any screen or menu entry
     shows what it does, its choices and keys (texts from settings_help.c
     and the settings table, the same as settings.ini comments)
   - a Help entry in the main menu: key map, how-tos (add a channel,
     zone, contact, record, send, USB files), mode quick guides
   - works with 7 (whole codeplug editable on the radio) so everything
     is doable without a PC; voice prompts read the help aloud
From the survey (feature-matrix.md section 4), after 4-8:
12b. key-assign: programmable keys (settles the key question), before 13
13. fm-signalling: CTCSS/DCS tone search, roger beep, VOX delay, PTT
    toggle, TOT alerts, 5-tone, MDC1200/FleetSync ID
14. dmr-extras: talker alias, call alert, radio check, emergency, colour
    code scan/finder, mic gain per mode
15. aprs-tnc: KISS TNC over USB, digipeater, station list/radar, beacon
    on its own frequency
16. field-tools: waypoints, MGRS/UTM, trip computer, coverage survey,
    radio check, GPX to a file
17. scope-scan-extras: peak hold, re-centre on the strongest, presets,
    listen on capture; scan lists, temporary exclusion
18. ui-safety: key lock, power-on PIN, blackout, volume lock, canned
    messages, battery calibration, crash log; frequency trim, build
    info on About, reboot to bootloader, diagnostics page
19. scripting: host-link command files with DELAY/LOOP/IF
20. mesh-messaging: multi-hop text over the data modes
    later: ALL mode, MMDVM hotspot, scrambler, QR code, audio FFT,
    satellites, NXDN, soft-modem RX filters (with FM copy), qdmr CPS
11. (last) themes: colour schemes for the UI, incl. high-contrast and
    mono styles, large home screen, boot screen with callsign (survey)
12. (last) games: breakout, pong; pong multiplayer between two radios
    over a modem mode, as a demo of 6

## Notes
- the radio's codeplug has no channels (channels.csv only has its header)

## Rules kept
- devcontainer builds, all 14 targets and tests before each merge
- no flashing or TX without your approval
- no push or PRs; you sign off the commits yourself
