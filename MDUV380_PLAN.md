<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# MD-UV390 feature plan (single session, one branch at a time, simple first)

Order from 2026-12-25: 4-8, then 13-20 from the survey, themes and
games last.

## Now
- flashed 2026-12-31: everything under Done is on the radio (719ebaf6).
  Tests waiting on the radio, USRP and equipment: MDUV380_TESTS.md.
  No branch waiting; single-threaded, no agents.
- next: the Future list below, top to bottom
- volume: asked the user (2026-12-26) whether the low half of the knob
  is reversed: setDacGain writes negative gains as two's complement low
  bits beside a sign bit; the translated datasheet omits the codec
  registers
- 16 kHz: settled (2026-12-26, user): the MD-UV3x0, DM-1701 and CS7000s
  play the speaker through the HR_C6000 DAC at 8 kHz, so they record and
  stream 8 kHz only (CONFIG_SPEAKER_RATE_MAX); 16 kHz files are
  downsampled on playback
- radio checks (no TX): MTP in-place edit with gvfs, safe removal with
  usb_files_exit=1, noise squelch on weak/noisy signals, themes, OOK
  preset list, POCSAG list, codeplug editing, DMR alias RX and CC finder,
  KISS RX with Direwolf, APRS station list, GPX log, tone search, help (#),
  scope keys 2/5, F1, GPS formats, low power levels on a dummy load
- needs TX approval: OOK preset send, KISS TX, DMR alias/call alert/radio
  check/emergency, mesh relay/ACK/send, file transfer send, TOT pre-alert,
  timer ends TX, PTT toggle, APRS digipeater
- radio test data to remove: OOK preset "ae", channels TEST ISM/TEST2
- the volume was full (16.5 of 16.8 MB) after test recordings; deleted,
  now 79 %
- later: MMDVM hotspot, scrambler, QR code, satellites

## Future: everything not built yet (updated 2026-12-26)
In working order. Radio-only checks and TX tests are in MDUV380_TESTS.md.

1. (blackout: done, see Done)
2. small open pieces (next: start here)
   - (read aloud, scope/recorder help, recorder level bar: done)
   - (codeplug M17 contacts and RX group lists, OOK preset frequency, USB
     VOX hang time: done. Zone side B dropped: a zone of the codeplug file
     has one list and side B selects its own zone)
   - (USB audio notice and handover, APRS telemetry: done)
   - microphone VOX: done (mic-vox)
3. scope-scan-extras rest (17): done (listen on capture, scan lists,
   temporary exclusion of a channel); open: importing the scan lists of
   the factory codeplug
4. field-tools (16): done (waypoints, trip computer, signal log, MGRS/UTM,
   GPX log)
5. voice-recorder stage 2 (4): sends done, on-air test open (TESTS 22);
   sfr parrot repeater (4a: unattended TX needs your approval)
6. ip-over-dmr (6b): all four stages done, on-air tests open (TESTS 23-25)
7. needs the RX audio tap (MCU samples of the received FM audio)
   - 5-tone selcall decode: done, on-air test open (TESTS 26); a "call"
     action and opening the squelch on the own ID are not built
   - MDC1200 / FleetSync ID: decode done (docs/specs/msk-id.md), on-air test
     open (TESTS 27); sending MDC1200: done, through the MCU audio path,
     on-air test open (TESTS 28); sending FleetSync not built (no source
     for the command of a PTT ID)
   - RX audio bandwidth: done, 300 to 3000 Hz (docs/hardware-facts.md 3)
8. raw KISS on the USB serial port: done, beside the host link on the same
   port; on-air test open (TESTS 29)
9. themes (11) rest: done, large home screen and boot screen
10. games (12): done, eight of them, all also between two radios over APRS,
    M17 or DMR; on-air test open (TESTS A13, B31)
    - done 2026-12-30: network tools (net-tools), Snake and Blocks as real
      games between two radios (games-versus), on the user's word
10b. IP over M17 and faster frames (user, 2026-12-30: "do ip over m17 and also
    turbo modes", "experiment with wider channels ... everything that might
    make it go faster"): built, see Done; on-air tests open (TESTS A15, A16)
    - left: more deviation for the wide ones, set in the radio chip (needs a
      measurement first); less than 0.4 s of listening before a transmission;
      soft decisions for normal M17 packets
10c. everything offered on 2026-12-30, approved by the user ("yes do all you
    have ok"), the parrot repeater and message encryption included. Both off
    by default; TX rules unchanged. After the bug hunt, in this order:
    1. done 2026-12-30: each bit weighed by how sure it is, in M17 voice,
       link setup, packets and BERT: about 1 dB, simulated
    2. M17 data:
       - done 2026-12-30 (m17-arq): confirmed packets,
         only lost frames are sent again (docs/specs/ip-over-m17.md)
       - done (m17-auto-speed): IP Speed Auto, from the answers
       - done (m17-compress): short UDP headers and
         compressed contents (10-14 bytes a packet, text 8-10 % shorter);
         the USB network sends at once on a channel quiet for long
       - done (m17-bundle): up to six confirmed packets in one transmission,
         one answer; gains with the fast speeds
       - done (file-share): one file to many radios,
         Files > Send to group, with spare pieces
       - waits for the USRP: more deviation (measure first)
    3. everyday: automatic key lock and PTT lock (done, auto-key-lock),
       microphone VOX (done, mic-vox; levels to check on the radio);
       nearest repeater by GPS (done, near-repeater);
       diagnostics page (done, diag-page, seen on the radio); next: satellite
       passes
    4. radar view of APRS positions, voice mail for missed calls, remote
       status of an own radio, weather sensors, OOK record and replay
    5. parrot repeater (4a): approved
    6. message encryption: approved; own code or a library is open, a
       library needs a word on its licence first; with a warning that most
       countries forbid it on amateur bands
       With a switch in the radio's settings that turns all of it off at
       runtime (user, 2026-12-30); off is the default
10d. new ideas of 2026-12-30, all approved by the user ("add all if
    possible"). After 10c, FX.25 and weather balloons first. Memory only
    while they run (10e), nothing in the RT-4D image:
    - weather balloons (radiosonde RS41, 400-406 MHz): position, height and
      the way there by GPS; 4800 baud like M17, receive only
    - APRS with error correction (FX.25, then IL2P): weak packets decode, old
      receivers still read FX.25
    - weather alerts of the US and Canada (SAME, 162 MHz), receive only
    - ships (AIS, 162 MHz, 9600 baud): needs the receive path above 3 kHz,
      not measured; so does 9600 baud packet (G3RUH)
    - time server (NTP) on USB Network, from the GPS clock
    - Morse trainer: hear and type letters
    - one-time codes (TOTP) by the GPS clock; the keys would lie unprotected
      in the files
    - text gateway: a text received in one mode sent on in another
      (transmits by itself: off by default)
10f. decoders for the devices heard on 136-174 and 400-480 MHz (user,
    2026-12-31: "add as many protocols as you can not only for 433 but for all
    devices that appear in the radio's freq band"). OOK mode only sends today.
    Receive only, no reference code copied, formats from published
    descriptions with the source named, one decoder per file with test
    vectors; not in the RT-4D image:
    - first measure on the radio: is on-off keying readable from the FM
      discriminator (24 kHz samples: noise without a carrier, quiet with
      one), from which pulse length on; how high the receive path reaches.
      Begun 2026-12-31 on 433.92 MHz over the USB sound card (8 kHz): in FM
      mode the audio is cut below 300 Hz and rolled off above, no use for
      pulses; in OOK mode it is flat from near 0 to 4 kHz, as the driver
      bypasses the filters. No clean pulse train seen yet, so a known remote
      pressed near the radio is needed, and 24 kHz samples from inside the
      firmware. Recordings and scripts: ~/Documents/radio-433-recordings
    - pulse reader (on-off times) and a list of what was heard: time, kind,
      id, values, raw times of unknown ones
    - fixed-code remotes, sockets, bells, door and motion contacts (the
      kinds OOK mode sends today)
    - weather and temperature sensors on 433.92 MHz
    - FSK sensors and tyre sensors, as far as rate and bandwidth allow
    - radiosondes 400-406 MHz (RS41, then others), pagers (POCSAG there;
      FLEX), AIS, wireless M-Bus and others in the band, if the
      receive path carries their rate
    - rolling-code remotes and alarms: shown as heard with their kind only,
      no replay
10g. missing against RadioFoundry and the other firmwares of the series (user,
    2026-12-31; whole list in `docs/feature-matrix.md` 6 on `mduv3x0p`):
    - done (dmr-calls): typed DMR target, reply time, PTT refused on a busy
      DMR channel, DMR tones
    - done (fm-everyday): PTT refused on a busy FM channel, talkaround and
      reverse (MONI+0 on a channel), low battery beeps
    - next, small: fixed position, DTMF from the keypad in TX
    - then: APRS beacons by time or movement and SOS (transmit by
      themselves: off by default), receive battery saver (measure the
      current), position in DMR voice, DMR voice level, locator and sun
      times, YSF rooms, DMR roaming
    - does less than elsewhere: delivery status of typed DMR texts, DMR
      monitor key, SSTV Doppler and ISS presets, scope span
10h. automation on the radio itself, without a PC (user, 2026-12-31): scripts
    in /scripts, macros, several in the background, events of the radio
    (messages, calls, signal, position, time), start at power-on; the same
    from the CLI. Transmitting off unless allowed, with limits. Branch
    `automation`.
    Merged 2026-12-31 (`docs/specs/automation.md`). Left: events for received
    files, SSTV pictures and raw DMR data.
10i. standby with the knob off (user, 2026-12-31): a setting keeps the radio on
    when the volume knob is turned off, dark and silent. What it still does is
    chosen by settings: receive, low power watch, record, log, run scripts.
    Transmits nothing by default. With the knob off the battery voltage reads
    0, so it needs a time limit. Back on: at once, as left. To check by hand:
    whether receiver and memory keep their supply with the knob off.
    First version merged 2026-12-31 (`docs/specs/standby.md`): stay on, time
    limit, TX off unless set. Low power watch done (rx-save). Left:
    what to do on entering (scan, dual watch, script), script events, PIN.
10h. network services (branch net-services, in work; user, 2026-12-31): TCP and
    HTTP server, /www from the flash, pages by scripts, configuration page,
    message board, test services, network password (UDP host link too).
    Running all the time when enabled: over USB, and over IP in DMR and M17
    with an own setting and an airtime limit. All off by default. Then docs in
    docs/guide/ (docs-guide) and the pager as a test partner (its own repo,
    branch digimodes).
    A menu chooses what the pages expose (position, history, all files, ...).
10i. merged 2026-12-31, not tried on the radio (net-clients): network clients, text web
    browser (HTTP only, no TLS: too much RAM; a proxy on the PC for https),
    telnet, raw TCP/UDP, IRC, DNS; and as servers a telnet/raw command line
    with the network password and a small chat room. Internet through the PC
    over USB, or through another radio with a PC. Over the air telnet and IRC
    keep the airtime limit; opening a page transmits, so only by the user.
10k. new protocols of the radio also on the pager and in its app (user asked,
    2026-12-31): FX.25 and RS41 queued for the pager agent after its browser;
    the app shows what the pager reports. Not SAME: 162 MHz is outside the
    CC1101's bands.
10j. done 2026-12-31: dark mode and replies-only transmitting: blackout
    "Everything", `standby_tx` "Answers".
10e. memory (docs/memory-use.md): about 125 KB flash free of 976 KB, but under
    1 KB of the fast RAM; heap free 27 KB in DMR, 40 KB in M17, 70 KB in FM. New buffers on the heap only. RT-4D: 8
    bytes of flash free, shared code must not grow there.
11. bug hunt over the whole tree; known:
    - fixed 2026-12-30: `rtxctl config set` right after a mode, frequency or
      menu change undid it (settings.ini was behind; saved first now)
    - fixed 2026-12-30: list files with lines the radio cannot read lost
      them on a save; contact list without memory crashed; Snake by radio
      ended by a pause; a contact added twice after a failed save; short M17
      packet lost after a cut one; unused bits of the M17 voice link setup
      were not cleared
    - fixed 2026-12-31 (hostlink-stack): the host link thread's stack could
      overflow (4436 of 4108 bytes at worst, now 2636; 1852 free on the
      radio after an import); a codeplug import writes the file once (395
      changed channels: 3 s instead of minutes); rtxctl sends it once
    - left: reading through the rest of the tree (recorder, host link, MTP,
      selcall and MDC decoders, drivers)
11b. forgotten items of the survey (`docs/feature-matrix.md` on `mduv3x0p`,
    sections 4 and 5), compared with the code on 2026-12-30 (user: "look
    again at the possible feature list"). Small and useful first:
    - squelch and tuning step as actions of the F1 key
    - automatic key lock after a delay; lock of the PTT too: done
    - APRS: acknowledge messages to us (transmits: off by default); beacon
      on a frequency of its own
    - microphone VOX: done
    - done 2026-12-31: frequency trim, F1 actions, APRS acknowledgements and
      beacons, equalizer and notch, converter offset, rigctld, OOK decoders,
      delivery marks, DMR roaming, relays, remote status, message encryption
      (see Done). Running: EMCOM tools, bug hunt
    - frequency trim (reference oscillator offset)
    - diagnostics page on the screen (free heap low mark, stacks, last reset)
    - average level of an over in the event log (it has the strongest)
    - display offset for an up/down converter
    - TX screen: microphone level
    - APRS radar view, satellite sky plot
    - nearest repeater by GPS position: done, from /gps/repeaters.csv
    - OOK: record and replay raw timings, more protocols, weather sensors
    - equalizer and tone notch for the soft-modem receive path (FM copy)
    - EMCOM tools: PACE channel plan, schedules, net control list
    - rigctld as a PC script over the host link
    - to check on the radio first: 6.25 kHz FM, receiving past the band
      edges, power-off after idle, power-on only with a key held
    - message encryption: approved, see 10c
11c. from the survey of 2026-12-31 (other firmwares; user: queue, build and test
    all useful ones without asking). A batch is one branch.
    - [x] A fm-codes, fm-call: DTMF decoder, squelch opened by the own 5-tone
          ID or a DTMF code, calling a 5-tone ID (the call is not tried on
          the air); a stored DTMF sequence is a quick text of the messenger
    - [x] B channel-tools: VFO to new channel, channel by number, find by name,
          contact with its own timeslot, actions on a caller in Last heard
    - [x] C aprs-beacons (beacon by time from FM is OK on the air): own symbol, comment, course and speed, smart
          beaconing and decay, beacon on its own frequency from any mode
    - [x] D upstream fixes since our base (118 commits, branch upstream-fixes):
          display transfer race, flash bus access, MDx VHF calibration
          frequencies (check VHF power and modulation), M17 link data and
          audio only from whole frames, M17 start (PR 536), tone squelch LED,
          GDx, CS7000 and Linux fixes. Not taken: the low pass before the
          microphone's decimation (95f7c420), soft Golay for the LICH
          (fd7e05c6), the default VFO when out of band (afb280f2)
    - [x] E comfort (merged; battery page, QR code and spectrum OK on the radio, the rest to try): battery time left and history, day/night theme, GPS
          satellite page, safe power-on, power-off when idle, fox hunt history,
          boot picture, QR code of position or callsign, audio spectrum
    - [x] F reports (over reports and full watch OK on the air, quiet stations not tried): radio check report per over (length, average, peak), stations
          that went quiet in net control, "Full watch" of more than two channels
    - [x] G settings profiles, digit shortcuts , zone by position (all OK on the radio)
    - [x] H more-receivers: marine DSC and ATIS, 406 MHz beacons, DFM sondes,
          FLEX, all OK on the air at 433.5 MHz from our generator. Left
          out: M10/M20 and iMet sondes (no public document). To check: the
          codes of FLEX come from a public article, not from the maker
    - [x] I TX audio: microphone compressor; CTCSS phase reversal tail
          (tail OK with the SDR: exactly 120 and 180 degrees; compressor to try)
    - [x] J lone worker timer (off by default), APRS iGate on the PC
          (not tried on the radio)
    - [x] flash freed (78 KB; 54 KB left after E, I, J, M): integer printf, packed
          tables and help texts, settings fields by a table. No %f in the
          firmware, scripts/test_printf_formats.py checks it
    - [ ] K (being built) large: MMDVM hotspot over USB, single frequency DMR repeater, "ALL"
          mode, NXDN. After everything else
    - [x] R web-pages (OK on the radio) (user, 2026-12-31): the radio's web pages with everything
          useful and interesting; a chat room in the browser for as many people
          as want, with who is there; a board that everyone can write to
    From the survey of TA8BMO and niche firmwares (2026-12-31):
    - [x] S digital-modes (NXDN, D-STAR both ways, P25 IDs OK on the air): NXDN 4800 and 9600 (voice with the AMBE+2 already in
          the tree), D-STAR header and slow data; then dPMR, YSF texts, P25
          identification. Voice of D-STAR and P25 needs one more decoder file
          each: the user agreed to the import on 2026-12-31
    - [ ] T (being built) packet at 4800 baud with IL2P; offline map; frequency counter and
          scope of the audio; receive-only lock; Doppler for SSTV; bearing by
          ear; cap on automatic answers; POCSAG copies combined; browser editor
    - [x] U every digital mode tried on VHF, both ways (user, 2026-12-31), at
          169.4375 MHz, 1 mW, after listening. Found: CW, APRS, POCSAG, RTTY,
          DTMF, Hell went out 6 kHz low (fixed). OK both ways: FM, DTMF,
          5-tone, MDC1200, DMR voice, M17, APRS, POCSAG, RTTY, CW audio, YSF
          (own radio both ends), SSTV, SAME, Hell sent, DMR text (received
          54 of 64 on VHF, 47 of 48 on UHF: weaker on VHF, reason open)
    - [x] V the PC app (scripts/companion) with all functions of the radio; all
          pages open and read with the radio, writing and sending not tried
    - [ ] X P25 voice: the order of its 144 bits is in no free document we
          found (TIA-102.BAAA); dPMR, YSF texts
    - [x] Y **DMR and Fusion voice sent by the radio was scrambled wrongly** in
          nearly every frame, fixed in 1f855da0. DMR measured: 2.5 wrong bits
          a frame before, 0 in 126 frames now. Fusion sends the same speech
          words as DMR now
    - [x] W demo files and a demo for every feature (docs/guide/demo.md),
          installed on the radio
    From the audit of the old plans (2026-12-31):
    - [x] L (branch safety-transfer, power cuts not tried on the radio) safety: done in upstream-fixes: no settings reload or sync while
          transmitting, less rtx stack, CSV work in its own thread. The
          settings are saved by a thread of their own (measure on the radio).
          Power-cut tests of the file system, and five faults they found
          (docs/specs/power-cut.md)
    - [x] M small leftovers: fixed position in beacons and other sent positions;
          script events for files, SSTV pictures and raw data; MDC1200
          emergency shown; SAME by county and with sound; rename a waypoint;
          crash report in the log; `#` help on every entry; import of factory
          scan lists; mesh to a callsign; read-only network password.
          Done in branch leftovers but two: the fixed position is branch
          fixed-position; factory scan lists need a backup of a radio with
          the factory codeplug (docs/specs/scan.md)
    - [x] N finer volume steps (asked by the user: 256 knob steps make 62 gains);
          cluttered message screens. Branch safety-transfer; the fine steps are
          a setting until they are heard on the radio (docs/specs/volume.md)
    - [x] O file transfer: resume, several files, compression; recording of YSF.
          Branch safety-transfer, tests only
    - [ ] P 8-bit framebuffer (20 KB of RAM) and pictures streamed by row
    - [ ] Q on-air decoders from the scratchpad into scripts/
    - left out: P25/YSF full rate voice and D-STAR (decoder, licence), trunking,
      remote monitor/stun/kill, raw replay of remotes, AIS and 9600 baud (the
      receiver is too narrow), more languages.
12. later, no order: ALL mode, MMDVM hotspot, scrambler, QR code, audio
    FFT, satellites, NXDN, P25 (needs an IMBE decoder: ask first),
    D-STAR (analog path only), DMRA AES-256 (legal question), soft-modem
    RX filters (with FM copy), qdmr CPS support
13. questions waiting on you: the volume knob's low half; whether other
    message screens are cluttered (13-mode list after New Message,
    inbox rows)

## Done (merged onto mduv3x0p)
2026-12-31, evening; the specs are in docs/specs/:
- net-clients: web browser, terminal, IRC, DNS; command line and chat room as
  servers, off by default; `rtxctl.py nc`
- afsk-level: deviation of APRS, RTTY, CW, Hell, DTMF, SSTV was 0.85 kHz
- relay-more: parrot, text gateway, status by radio, encrypted texts
- filters-rig: equalizer, tone filter, converter offset, rigctld on the PC
- ook-rx: 433 MHz remotes and sensors, raw capture (`rtxctl.py ook`)
- gaps-more: delivery marks, DMR roaming, position in DMR voice, voice level,
  Fusion DG-ID, ISS presets, listen to all DMR
- no-settings-sector (user's decision), less-flash: 177 KB more flash
- fec-interop: FX.25 and IL2P as other stations read them
- config-set, everyday-more, field-more, quicker-checks, decoders, m17-tx-start
- fm-everyday (eb7d8419): busy FM channel, talkaround and reverse, battery
  beep; docs/specs/fm-everyday.md
- dmr-calls (c0e4ab55): whom PTT calls in DMR (typed ID, contact picked, call
  heard last), refused PTT on a busy channel, tones; docs/specs/dmr-calls.md.
  `rtxctl.py screenshot`, `BUILD_CM4` of build_all.sh
- hostlink-stack (719ebaf6): host link stack and codeplug import in one pass, see
  Future 11; `scripts/stack_depth.py` finds the deepest path of a thread
- m17-fast: Settings > M17 > IP Speed, 1.3 to 5 times the data in a packet
  frame, experimental and of our own; Preamble 160, 80 or 40 ms; packets of
  the PC that wait share one transmission. Spec docs/specs/m17-fast.md
- m17-ip: USB Network, tun, ping and file transfer between radios also in
  M17, as IPv4 packets. Fixed: pings were not answered while the top bit of
  the millisecond clock was set. Spec docs/specs/ip-over-m17.md
- net-tools: Tools > Ping (DMR) and Packets heard (DMR); DMR Extras > Answer
  pings (dmr_ping_reply, off by default). Spec docs/specs/net-tools.md
- games-versus: by radio, Snake is two snakes on one field after the same
  food (rounds of 8 cells), in Blocks cleared rows come up on the other's
  field. Gameplay and the course between radios in docs/specs/games.md
- games: Menu > Games: Breakout, Pong, Blocks, Snake, 2048, Mines, Chess,
  Four in a row; alone, two players here (board games) or with another radio
  (setting games_radio, off by default). Fixed on the way: M17 mesh frames
  went to INVALID instead of ALL and were dropped by receivers; the Files
  screen could not send a file over DMR because it blocks the PTT
- large-home: Settings > Display > Home screen (Normal, Frequency, Channel)
  and Boot screen (Logo, Callsign), both as before by default. Fixed: a text
  too wide for its line could lose its last words instead of shrinking
- kiss-serial: Settings > APRS > KISS serial, off by default: a KISS program
  opens the radio's serial port itself, rtxctl still works on it
- rx-bandwidth: received FM audio measured, 300 to 3000 Hz
- msk-id-tx: the own MDC1200 ID at PTT press, release or both, off by default
- msk-id: MDC1200 and FleetSync ID of the caller in FM, beside the 5-tone one
- selcall-rx: 5-tone ID of the caller in FM on the main screen, in the log
  and Last heard; "Never" for sending; USB sound rings moved to the heap (the
  static RAM was full: 3 KB free now)
- dmr-udp-compress: compressed UDP/IP headers of DMR data, read always, sent
  for the PC's packets with the setting UDP compress, off by default
- usb-network: main menu > USB Network, the radio as a USB network card (NCM,
  ARP, DHCP, ping, host link over UDP), setting USB net TX, off by default
- dmr-confirmed: confirmed DMR data, rates 3/4 and 1, `rtxctl.py tun` and
  `send-data` with `--confirmed`, setting Data ack
- ip-over-dmr: `rtxctl.py tun` sends only what it should, tested against
  the kernel's TUN driver
- recorder-stage2: a WAV sent in M17, DMR and DMR2 (encoded on the way),
  `.c2` and `.amb` in FM (decoded on the way)
- gps-survey: Settings > GPS > Signal log, Off/2/5/15 s: position and mean
  signal level of the channel to `/signal/YYYYMMDD.csv`
- gps-trip: GPS screen 3: distance, time on the move, average and top
  speed, climb, descent since power-on; 9 resets
- gps-waypoints: `/gps/waypoints.csv`; GPS screen 1 marks, 2 lists, Enter
  leads to one (distance, bearing or turn), 9 deletes
- scan-lists: contents of the scan lists in `/cps/scanlists.bin` (32
  channels each), edited in the channel editor or with `rtxctl.py scan
  list`; a channel scan goes through the channel's list (setting)
- scope-listen: setting "Auto listen" (10/15/20 dB over the noise): the
  scope stops on a signal, listens, sweeps on after the scan hang time; `#`
  leaves a signal alone until it is gone
- scan-exclude: setting "Scan delete" (This scan / Power off): `*` during a
  channel scan leaves the channel out until power-off, `-` in the list
- usb-audio-priority: with the PC recording, SSTV, M17 and the data modes
  got no audio at all; the PC's stream now stops before such a mode starts
  and returns after it, with a notice on the main screen
- aprs-telemetry: base-91 and old Mic-E telemetry as values; type byte of
  Yaesu and others dropped, so their altitude is read
- codeplug-rxgroup-m17: M17 contacts (mode, callsign) and RX group lists
  edited on the radio; an M17 channel calls its contact when no
  destination is set
- ook-preset-frequency: optional freq_hz column and TX freq in the editor
- usb-vox-hang: FM > USB VOX, 0.1 to 3 s
- fs-list-timeout: rtxctl and the companion app list long directories
- prompts-on-volume (848abd5f; user: "make large parts of flash optional if
  data"): the MD-UV3x0 firmware has no voice prompt clips any more, 118 KB
  of flash freed (754 -> 636 KB). They are optional files in /voice:
  `rtxctl voice` or USB Files copies voiceprompts.vpc and voicewords.vpw.
  -Dvoice_prompts_in_flash=true links them in (docs/specs/voice-data.md).
  Next largest data: two 16 KB AMBE Golay tables (needed in real time),
  help texts and fonts (each under 25 KB): left in flash
- read-aloud (59eaa5d4): help pages are read aloud word by word from
  /voice/words.vpw, 976 words, 242 KB (docs/specs/read-aloud.md); at voice
  level Medium/High on opening, F1 stops/starts. Fixed: clips added by
  vpc_tool ended in a frame of the next clip. build_all.sh builds its
  directories in parallel
- blackout (f28cbae2): Settings > Security > Blackout, Off / LEDs / LEDs
  and screen (docs/specs/blackout.md). OpModes light LEDs through
  rtx_ledOn/Off, which honour rtxStatus ledsOff; with "screen" RX/TX do
  not wake the backlight. Flashed; radio checks in MDUV380_TESTS.md B14
- pin-lock (03ce64f9): power-on PIN, Settings > Security > PIN (4-8
  digits, empty = off). Locked: TX inhibited from boot, every key but the
  screenshot combo on the lock screen; host link `config set
  'ui.pin=""'` clears it. Checked on the radio: wrong PIN, right PIN,
  asterisks in the list, clearing, # help
- mic-e (020b1ddd): APRS Mic-E decoding (position, message, speed,
  course, altitude, status text) into the station list; hand-built
  vectors from APRS 1.0.1 ch. 10. 4 min on 144.800 indoors heard no
  station at all: MDUV380_TESTS.md B9b
- dcs-search (5d97d203): Tone search finds DCS codes too, both
  polarities (CDCSS detector stepped, 450 ms a code, ~94 s sweep);
  Settings > FM > Search for All/CTCSS/DCS. Menu checked on the radio;
  search on a DCS signal in MDUV380_TESTS.md B3
- selcall (2cf6fc91): Settings > Selcall: own 5-tone ID (ZVEI1, CCIR,
  EEA) at PTT press and/or release, before the roger beep; tone
  sequences now wake at each note end (exact EEA 40 ms). Settings lists
  show strings and have # help (DMR Extras, Recorder too); digits-only
  string settings. Page and ID entry checked on the radio; TX in
  MDUV380_TESTS.md A3b. Decode is stage 2 (RX tap)
- roger-beep (9c16bdc1): Settings > FM > Roger beep (Off, Beep,
  High-low, Rising, K, Chirp), AT1846S tone 1 at PTT release before the
  tone tail; PTT again cuts it, timer/inhibit end without it. Menu
  checked on the radio; TX checks in MDUV380_TESTS.md A1-A3
- msg-menu-pages: Messages menu is New Message, Inbox, Contacts, SSTV,
  Settings; SSTV rows and the message settings (with Clear Inbox) on
  their own pages, Esc back a page (user: "message ui is too cluttered")
- volume-lock (fb733a44): Accessibility > Volume lock keeps the knob's
  volume (volume_lock 0 knob, 1-255 level; new settings byte at the end)
- help-scope-rec: scope and recorder keys in Menu > Help
- rec-level: level bar on the recorder screen while recording a WAV
- pocsag-save: pages appended to /pocsag/pages.csv (POCSAG > Save
  pages, on by default), from the device thread outside RX/TX
- config-first: /config CSVs exported at the first boot with a volume
- canned messages: already there as quick texts (/msg/quick.txt)
- usb-rate (8f1e7781): the USB sound card shows the rate the audio runs
  at, 8 kHz both ways here, so the radio resamples nothing; FM > USB 48k
  (usb_sound_48k) brings back 48 kHz. Radio: 5 s capture = 80000 bytes,
  playback in real time
- usb-spk (894af476): FM > USB spk (usb_sound_spk, off by default): the
  PC's audio to the speaker in RX, duplex with the recording stream;
  received audio, prompts and playback take the speaker. Radio: tone on
  the speaker path, refused while the squelch is open
- vcom-dtr (e211c26b): the USB serial port writes only while a PC
  program has it open (DTR); a write sleeps after 2 ms. Fixed the host
  link dying during recordings (each write spun 500 ms when nothing read)
- audio-loop-owner (1095dfe6): FM TX, recorder and USB sound card each
  own the audio loop; start/stop under a lock. Fixed the lockup (battery
  pull) when a recording took the input from the PC stream
- adc-halt-wait (c2be7a4a): DMA halt waits until the stream stopped
- wav16-play (e483d149): 16 kHz WAV plays at its speed on 8 kHz speakers
- mtp-edit (57193139): MTP in-place writes (Android edit extension) for
  gvfs/kio "Operation not supported"; fs_truncate
- ook-name-input (48a55b81): OOK preset name takes the first key
- csv-import-case (6c1d3527): CSV keywords in any case, refusals logged
  with the column and shown in the companion
- Copilot integration (8d5d1e97): Robot 36/72 SSTV TX, ADPCM WAV, stall
  recovery, codeplug import append, voice prompt index from flash; its
  binary host-link config writes stay out (TX race)
- companion-app (55077073): web app (Web Serial) + `rtxctl serve [--app]`:
  status, screen + keypad, settings, files, scope, audio panel, PTT behind
  "Allow transmit"; scripts/companion/README.md
- modem-files (5db3b5ac, 6): file transfer between radios over DMR data
  (CRC per chunk and file, ACK/NAK), zone share as CSV, Files menu
  actions, rtxctl xfer-*/zone-*; file_rx off by default
- audio-rate (d8157770): audio_rate 8/16 kHz for WAV and USB capture, TX
  stays 8 kHz; 16 kHz stalls on the radio (see Now)
- settings-defaults (4a8dab42): default settings by field name in
  core/settings_default.c
- mesh-msg (6105869b, 20): mesh messages over M17 text, relay/ACK off by
  default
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

## Next (the original order, kept for its numbers; Future above is current)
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

## Last step, when all tasks above are done (user, 2026-12-31)
- [ ] update everything out of date in the whole repository. A first scan found
      143 places: guides, features.md, feature matrix, host link document,
      superseded reports and plans, comments, help texts, the PC app. Scan
      again after the last merge; the work is not finished before this.

## Notes
- the radio's codeplug has no channels (channels.csv only has its header)

## Rules kept
- devcontainer builds, all 14 targets and tests before each merge
- no flashing or TX without your approval
- no push or PRs; you sign off the commits yourself
