<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# MD-UV390 Plus: tests waiting on the radio

Compiled 2026-12-26 from `MDUV380_PLAN.md`, `MDUV380_PROGRESS.md` and the
specs. The radio runs `mduv3x0p` e109d9b0. Tick an item off (or move it to
the plan's Done entry) when it has been run; note the result next to it.

Done today without TX: the Messages menu pages, Settings > FM > Roger beep
present (shows OFF), Settings > Selcall and its keypad ID entry.

## A. With the USRP (B210), ISM 433.05-434.79 MHz, lowest power

Allowed without asking (433.5 MHz, Min or 1 mW, short overs). B210:
antenna on TX/RX of channel B (A has the WiFi antenna: never
transmit there), receive on "TX/RX"; carrier offset
`--offset 803`; `scripts/sdr_test.py`.

1. Roger beep, each pattern (Beep, High-low, Rising, K, Chirp): hear it,
   note lengths (180/90 ms etc., 30 ms steps), the tone deviation (wanted
   about 2.5 kHz on 12.5 kHz), no microphone audio during the beep.
2. Roger beep + tone tail on a CTCSS and a DCS channel: beep first, then
   the tail, then the carrier drops; PTT again during the beep brings the
   mic back without a carrier gap.
3. Roger beep and the TX timer: a timed-out over ends with no beep.
3b. 5-tone ID (Settings > Selcall, ID 12234 is set, standard Off): each
   standard at press, release and both; decode the B210 recording (tone
   frequencies, 70/100/40 ms lengths, the repeat tone in 12234), mic
   joins after the ID at press, ID then roger beep at release.
4. FM TX through the MCU (Settings > Recorder > FM TX rec): deviation
   against the normal mic path.
5. Recording sent in FM (Recorder 5, Files > Send): level, deviation.
6. TX timer pre-alert and "timer ends TX".
7. PTT toggle: a short press latches TX, the second ends it.
8. Low power levels Min/1/5/10/25 mW: relative level on the B210 (absolute
   values need item C1).
9. OOK preset send; POCSAG TX; DTMF/CW/Hell from the messenger.
10. KISS TX (APRS from the PC), APRS digipeater relaying a B210 packet.
11. M17 and DMR on ISM: mesh relay/ACK/send, file transfer send, DMR
    talker alias TX, call alert, radio check reply, emergency (to the B210
    as receiver or a second radio).
12. Blackout in TX: PTT with Blackout = LEDs, no red LED.
13. Games > Radio games On, a second radio with the same firmware on a
    433 MHz ISM channel, lowest power: chess and pong in APRS, M17 and DMR
    (needs a DMR ID). With the USRP alone: the invitation decodes in APRS and
    M17. Leaving a game ends the transmissions of both.
    Also: Snake (do both radios show the same after each round, how long is
    "Wait") and Blocks (rows arrive, the winner is told).
    Tools > Ping (DMR) to a radio with DMR Extras > Answer pings, or to a PC
    with `rtxctl.py tun`; Packets heard on a third radio.
14. M17 mesh message: received by a second radio (it went to INVALID before
    1da6da65). A file sent from the Files screen in DMR.
15. IP over M17, DMR ID set, lowest power on 433 MHz ISM: Tools > Ping to a
    second radio with Answer pings on. With the USRP alone: the ping decodes
    with `m17_replay_tool`, and a recorded one is answered.
16. M17 > IP Speed, from 1.3x up: which speeds arrive, first at a strong
    signal. Look at the eye of 9600 and 12000 symbols/s on the B210: do
    transmitter and discriminator pass them. Occupied width against 25 kHz.
    Then Preamble 80 and 40 ms at normal speed.
17. Confirmed packets in M17: USB net TX
    Confirmed on one radio, DMR Extras > Answer confirmed data on the other,
    `rtxctl.py send-data --confirmed`. Is the answer heard, or does it come
    before the sender listens again (100 ms)? At a weak signal: only the lost
    frames are repeated (`m17_replay_tool -v` on a B210 recording).
    Then IP Speed Auto: which speed does it settle on, and does it come down
    when the signal gets weaker?
    Then UDP compress All at the sender: do pings and a text file over the
    USB network still arrive whole?
    With USB net TX Confirmed and IP Speed 5x: is a file over the USB network
    faster than before, when several packets wait?
    Files > a file > Send to group with File receive on at the other radio, in
    DMR and in M17: does it arrive in /inbox, and does the receiver stay
    silent?
18. Weak M17 signals: lower the USRP's level step by step, count the voice
    frames received; the simulation says about 1 dB better than 78e8ec0d.

## B. Radio only, no TX

1. Volume knob: does the volume jump loud after silence and get quieter
   when turning up from the minimum? If yes, `HR_Cx000::setDacGain`
   encodes negative gains wrongly (fix waiting on the answer).
2. Other message screens cluttered? The 13-mode list after New Message,
   inbox rows.
3. Tone search on received signals (needs FM signals with a tone): a
   CTCSS tone, a DCS code normal and one inverted; Search for All, CTCSS
   and DCS; time to find (DCS dwell 450 ms is a guess; check whether the
   CDCSS flags also report the other polarity, which would halve it).
4. Noise squelch on weak and noisy signals (values from a reference, to
   confirm).
5. (done 2026-12-30) RX audio bandwidth: 300 to 3000 Hz at -3 dB, normal
   de-emphasis, about the same at 12.5 and 25 kHz.
6. MTP: in-place edit with gvfs, safe removal with `usb_files_exit=1`.
7. Themes, OOK preset list, POCSAG list and Save pages, codeplug editing.
8. DMR talker alias RX and colour-code finder (needs a DMR signal).
9. KISS RX with Direwolf; APRS station list; GPX log while walking with
   GPS.
9b. APRS on 144.800 with an outdoor antenna (RX only, no TX in APRS mode
   unless a message is sent): Mic-E stations (Kenwood/Yaesu handhelds,
   cars) show a position and "En Route 20kn 251 ..."; compare with
   aprs.fi. Indoors on 2026-12-26 nothing was heard in 4 minutes, not
   even plain positions: check the AFSK RX too.
10. Help (# held on a settings entry), scope keys 2/5, F1 actions, GPS
    formats.
11. USB sound card: `arecord -l`, record at 48 kHz, PC audio to the
    speaker in RX.
12. `rtxctl crash` after the earlier freezes (UI recording, playback plus
    USB plug): nothing recorded since 84c778bd is the goal.
13. Power-on PIN with a real power cycle: set one in Settings > Security,
    Save Settings, switch off and on; the lock screen comes up and PTT
    does nothing until the PIN is right (with the USRP: no carrier).
14. Blackout (7812e7cb): Settings > Security > Blackout. LEDs: FM with
    the squelch open, no green LED; a lit LED goes dark on choosing it.
    LEDs and screen: let the backlight time out, open the squelch, it
    stays dark; a key still wakes it. TX side (no red LED, no backlight
    wake on PTT) with the USRP, needs TX approval.
15. Voice (2e7512f4), by ear: Voice level High, Menu > Help reads the
    key map; are the words clear, the gaps between them short enough, the
    pauses at line ends right? # held on a setting reads its help. F1
    stops and starts it, Esc and PTT end it. The ordinary prompts
    (channel, frequency, menus) come from /voice/prompts.vpc now: any
    delay before they start?
16. Codeplug editor: a new M17 contact with a callsign, reopened after
    Save; an M17 channel with that contact and no destination set; adding
    an ID to an RX group list from a contact (typed IDs are checked).
    With the USRP (A): the M17 channel's over carries the contact's
    callsign as destination; an OOK preset with a TX freq in the ISM band
    is sent there and not on the VFO; USB TX Auto lets go after the USB
    VOX time (0.1, 0.5 and 3 s).
17. APRS telemetry: a real or USRP frame with `|ss11|` in its comment and
    a Yaesu Mic-E one with an altitude, in the station list. M17 and SSTV
    receive a signal while a PC program records from the sound card.
18. Scope with Auto listen 10 dB: a carrier on 433 MHz ISM is found and
    heard, the sweep goes on 2 s after it stops, `#` leaves it alone while
    it lasts. Needs the USRP or a second radio.
19. Waypoints outdoors, GPS on: 1 on the GPS screen stores the position, 2
    and Enter lead back to it; walking above 3 km/h the L/R turn matches.
20. Trip outdoors, GPS on: 3 on the GPS screen; distance and average agree
    with a phone over a kilometre or more, standing still adds nothing.
21. Signal log outdoors, GPS on, Settings > GPS > Signal log 5 s: walk or
    drive on one channel, then read `/signal/YYYYMMDD.csv` on the PC.
22. Send a recording, lowest power on 433 MHz ISM with the USRP or a second
    radio: a WAV in M17, DMR and DMR2, a `.c2` and an `.amb` in FM. The
    speech is whole, the deviation in FM as with a WAV, PTT cuts it short.
    Then `rtxctl.py stacks`: "c2 pipe" and "ambe pipe" keep some free.
23. Confirmed DMR data, lowest power on 433 MHz ISM, with the USRP or a
    second radio (Data ack on there): `rtxctl.py send-data --confirmed` at
    `--rate 1/2`, `3/4` and `1` says "delivered". Unknown until then: does
    the HR_C6000 send and receive 18 and 24 byte blocks as documented, and
    does the sender hear the answer right after its own TX? Then
    `rtxctl.py tun --confirmed` and ping. Look at the rtx stack after it.
24. USB Network with a DMR ID set, a DMR channel on 433 MHz ISM at lowest
    power, USB net TX On, then Confirmed: ping a second radio (or the USRP)
    from the PC; `ping -s 1000` goes in fragments; with a busy channel the
    PC reads "host unreachable" after 10 s. Also: does the mode work with
    Windows 10/11 and macOS (no TX needed)?
25. UDP compress All: a UDP packet through USB Network reaches a second
    radio of ours, and one of another make if there is one (no capture of a
    real compressed header was at hand to check against).
26. Selcall > Show callers with ZVEI1, CCIR and EEA: a second radio (or the
    USRP on 433 MHz ISM) sends an ID at PTT press and at release; it shows
    on the main screen and in Last heard, also with automatic recording on.
27. Selcall > Data IDs: a real Motorola (MDC1200 PTT ID) or Kenwood
    (FleetSync) radio, or the USRP on 433 MHz ISM with audio written by
    `msk_id_test "[.write]"`: the ID shows on the main screen.
28. Selcall > Send MDC1200, lowest power on 433 MHz ISM with the USRP or a
    second radio with Data IDs on: the ID at press and at release is read,
    the microphone follows it with no gap or click, PTT again during the ID
    at release keeps the carrier. Measure the deviation of the ID (amplitude
    8000 is a guess) and of the voice after it.
29. KISS serial On, APRS mode, Direwolf's `kissutil` or Xastir on
    /dev/ttyACM0: stations heard on 144.800 MHz appear (no TX, KISS TX Off).
    Then KISS TX On at lowest power on 433 MHz ISM with the USRP: a frame of
    the program is decoded.
30. Boot screen Callsign, with a callsign set (it is still N0CALL) and a real
    power cycle. Home screen Frequency and Channel: readable outdoors, and
    the caller's line during a DMR or M17 call.
31. Games by hand: do Breakout, Pong, Blocks and Snake run smoothly and at a
    fair speed; does Chess at Hard answer soon enough in the middle game.
32. Key lock: Settings > Security > Auto key lock 10 s and Lock PTT On; the
    keys lock on the main screen, the PTT does nothing, MONI + 9 unlocks.
33. VOX, on 433 MHz ISM at lowest power, somebody listening: Settings > FM >
    VOX (TX). Which level keys with speech at 5, 15 and 30 cm and not with
    the room's noise? How much of the first word is missing? Does VOX hang
    1 s hold between sentences? Does the radio stay in RX after its own
    beeps and after a received over? Battery use with VOX on.
34. Nearest repeater, GPS on with a fix: put `/gps/repeaters.csv`
    (docs/specs/nearest-repeater.md), GPS screen, 4. Order and distances
    right? With some hundred lines, how long does the screen wait? Enter
    tunes the VFO, 1 leads there.
35. DMR calls, with a DMR ID set and a second DMR radio on 433 MHz ISM at
    lowest power (Settings > DMR Extras): Reply time 5 s, private call to
    this radio, PTT within 5 s: does it reach the caller, and the contact
    again later? Busy channel: is PTT refused during the other's call, and
    not in the same press after it? Call tones All: is the start tone early
    enough, and is none of it transmitted?
36. FM, by hand: Settings > FM > Busy ch. Refuse, PTT on a channel in use
    (it must not transmit): low tone, "busy" on the screen, still refused
    when the channel gets free, until PTT is released. Settings >
    Accessibility > Battery beep On: two low beeps at 20, 10 and 5 %.

## C. Needs your hands or other equipment

1. Dummy load and power meter: the low power levels in mW, the Low pwr
   trim.
2. TX outside ISM (repeaters, ham channels, PMR): only with your
   approval, per overs.
3. Remove the test data: OOK preset "ae", channels TEST ISM / TEST2.

## On the air with the USRP, 2026-12-31 (433.5 MHz, 1 mW)

- Done, radio to B210: DMR text and voice, FM, M17 text, POCSAG, APRS, RTTY,
  CW, DTMF. B210 to radio: DMR text and voice, FM, M17 text, POCSAG, APRS,
  RTTY.
- To do: DMR reply, refused PTT and tones (35, 36), M17 voice, SSTV, YSF,
  file transfer, a DMR repeater (your approval).

## D. Host side (no radio)

- `settings.ini` on the radio is the last saved file: `rtxctl config get`
  lacks settings added since (roger_beep, volume_lock) until the next
  save. Not a fault; noted so a missing key is not taken for one.

### Later the same day, `mduv3x0p` 8ddca7a8

- [x] Transmit and receive: DMR2 voice, M17 voice, YSF voice.
- [x] M17 deviation 0.2 dB from ideal, 30 of 30 frames decoded, end marker.
- [x] FM busy channel Not on signal: sends on a free channel, refuses at -56 dBm.
- [x] DMR busy channel: Not in calls refuses in a call; Not on signal refuses on
  DMR and on FM, sends on a free channel.
- [ ] By hand: M17 and YSF with the PTT key and the microphone (the tests used
  the PC's PTT, which sends silence).
- [ ] Repeater DMR, private call and answer, tones, SSTV, Hell text, files.

### New modes and receivers, 2026-12-31, 433.5 MHz

Signals of scripts/dv_test.py and scripts/gen_signals.py, 1 mW from the radio.
- [x] DMR voice sent: first and second word of 126 speech frames without a wrong
  bit (before the fix of the encoder 2.5 wrong bits in the second).
- [x] NXDN 4800 sent; 4800 and 9600 received. D-STAR sent and received, with
  callsigns and text. P25: ID, talkgroup, NAC.
- [x] FLEX 1600, 3200 (2 and 4 levels), 6400; DSC distress and test; ATIS; 406 MHz
  beacon and self-test; DFM; RS41.
- [x] SAME, "All" shows the weekly test, "Warnings" leaves it out as meant.
- [x] VHF, 169.4375 MHz: SAME, SSTV both ways, Hell sent, DMR text received.
- [x] Roger beeps 1, 3, 4, 5; tone tail 300 ms with 88.5 Hz (no tone, then the
  carrier ends) and with DCS (134.4 Hz at the end).
- [x] Tone search: 100.0 Hz found within 7 s. DCS search not tried.
- [x] DMR private call sent and received (own call played back with the ID
  2319998), Reply time: the PTT answers the caller with a private call.
- [x] DMR talker alias and the position in a call (fixed position sent, own call
  played back). TX timer 0:30 with end: 30.0 s of a PTT of 34 s.
- [x] save-channel (2.8 s), channel by number; the channel list restored.
- [x] PC app: all 15 pages open and read without an error. Codeplug and settings
  take 10 to 13 s. Run `python3 scripts/test_companion.py` on the PC as well: the
  build container has no node and leaves the tests of the pages out.
- [ ] By hand: PTT + `#` (1750 Hz) and PTT + digits (DTMF). Not possible with the
  PTT of the PC, which sends the audio of the PC.
- [x] Fusion voice after the fix: the words A and B of the silence sent are those
  of DMR (0x002; 0x2B9, 0x2D9, 0x2B3), before 0x1BD, 0x1DD.
- [ ] DMR, NXDN, D-STAR with a radio of another maker,
  and by ear.

### Settings saved in the background (branch settings-save)

- [x] FM, a change and 2 s later a PTT of 2 s: logged as 1.9 s, three of three.

- [ ] `rtxctl config set contrast=...`, 2 s later `rtxctl ptt 2`: the over is
  2 s long at the SDR, not 1.3 s; keys and screen go on meanwhile.
- [ ] PTT held 1 s after a change, for 10 s: `config get` afterwards has the
  change, the log has no "skipped" line after a restart.
- [ ] VFO switched to DMR with the keys, restart: no "skipped" in the log.
- [ ] Change, power off within 1 s, on again: the change is there.
- [ ] A screenshot during a PTT from the PC; `rtxctl stacks` (settings,
  picture, usb sync) and `rtxctl memory` afterwards.

### Network services on the radio (2026-12-31)

`mduv3x0p` 4015a050, Linux PC, USB cable:
- [x] Ping 3 ms, time, echo, SNTP, status page; login with the password, wrong
  one refused; channels, files (11 KB in 0.4 s), message board (a forged form
  refused); 40 pages in a row in 1.1 s; `rtxctl.py -p udp`.
- [x] /sys, settings.ini and `config get` refused over the network, also with
  `..`, `%2e` and `//`.
- [x] By radio, M17: the pager's browser opened a TCP connection and got the
  answer 401 (login needed).
- [ ] Pages by scripts, a whole page by radio, DMR, host link by radio, the new
  default addresses 10.184.x.y, Windows, a phone.
- Open: with the menu open the radio answered nothing by radio; repeat with
  `everyday-more` merged.

### M17 and System Fusion transmitter (2026-12-31)

433.5 MHz, 1 mW, measured with the USRP, before and after:
- Outer symbols M17 1.84, now 2.40 kHz; System Fusion now 2.74 (2.70 wanted).
- Carrier on frequency within 30 ms of the PA, before the preamble; it was 6 kHz
  off and slid into the preamble.
- FM still starts clean. Not measured: VHF, other power levels.

### Radio and pager in the other modes (2026-12-31, evening)

433.5 MHz, radio 1 mW, pager -30 dBm.

| Mode | Radio to pager | Pager to radio | By the SDR |
|---|---|---|---|
| APRS plain | 11 of 16 with registers set by hand, 0 without | 2 of 2 | Dire Wolf reads both |
| APRS FX.25, IL2P | not tried again | 1 of 1 each | Dire Wolf: no errors |
| POCSAG | not tried | yes | deviation 4.2 kHz |
| RTTY | no, pager | yes, with "XX" behind | deviation 2.2 kHz |
| CW | yes | not tried | |
| DMR text | no, pager | not tried | |
| M17 ping | 6 to 7 of 10; 1 of 10 after the pager's AFC went wrong | yes | |

Deviation of APRS: 0.85 kHz before, 2.8 kHz (25 kHz) and 2.3 kHz (12.5 kHz) now.
Settings kept over the removal of the settings sector: compared, all the same.

**To restore after the tests:** `ui.display_timer=6`, `net_services=0`,
`net_password=`, `net_change=0`, `net_air=0`, `dmr_ping_reply=0`,
`net_page_*=0`, the files in `/www` and the note on the board; then FM, 430 MHz,
25 kHz, 1 W, side A.

### M17 with the pager as the other station (2026-12-31)

433.5 MHz, radio 1 mW, pager -30 dBm, a few metres apart; measured by the
agent of the pager project.
- Texts radio to pager 8 of 8, pager to radio 4 of 4. Pager pings the radio,
  32 bytes: 10 of 13 answered, about 620 ms.
- Open on the radio: M17 deviation of the outer symbols about 1.76 instead of
  2.4 kHz; the carrier swings by several kHz for 150 ms at the start; M17 goes
  deaf after a text refused by a TX inhibit (being fixed, `everyday-more`).

### Dark mode, answers alone, RX after TX, `mduv3x0p` aeccf2aa (2026-12-31)

433.5 MHz, 1 mW, a confirmed DMR packet of the radio recorded with the USRP
and played back to it (port B).
- Before the fix: after a packet sent nothing was decoded until the next
  configuration, with the signal at -66 dBm. After it: 4 of 4 requests in a
  row answered, 2 of 2 received after an own packet.
- Dark, with Messages left open: `standby_tx` Off: no answer, own packet
  refused. Answers: the answer was only scheduled ("0 keyed"), **not sent**,
  own packet refused. On: both sent.
- Cause found: the check at keying refused what the first check had let
  through. Also hit pings and game packets sent from their own screens (DMR).
  Fixed in 27fc42b0, unit tests now look at the keying. Flashed and repeated
  the same day: "Answers" in the dark: 4 of 4 requests answered and keyed, own
  packet refused; two pings from their screen keyed, carrier seen by the USRP;
  a file transfer to nobody keyed its first packet. Game packets: unit test
  only. No second radio took part, so delivery is not shown.
- `rtxctl.py dual a` does nothing while the window "Transfer failed" is open,
  and does not say so.
- Many answers said "CRC error": the playback was off frequency (fine from
  +150 Hz, poor at -352 Hz, the offset used in earlier tests).
- Not tested: the menu key held by hand to wake it, dark mode after power-on,
  M17 answers in standby, whether FM and M17 reception after a transmission
  got better too.

### Battery saver and F1, `mduv3x0p` acb01815 (2026-12-31)

- F1 short and long both open Messages (keys sent over the host link).
- Battery save Always, side B, 433.5 MHz, USRP port B, one call per case,
  seconds in the event log with the saver off / 0.2 s / 2 s: FM 4.8 / 4.7 /
  3.7, M17 2.4 / 2.4 / 1.9, DMR 1.7 / 1.0 / not received, System Fusion 1.7 /
  1.6 / 0.8 without destination.
- Not tested: how much current it saves (needs an ammeter), "Knob off" with
  the knob, texts while asleep, the PTT from sleep.

### Standby with the knob off, `mduv3x0p` b37f71d1

- [x] The settings are taken over the host link; the radio runs as before.
- [ ] By hand, without the USB cable: Settings > Security > Knob off: Stay on.
  Knob off: dark and silent, no click of the power. Wait a minute, send it a
  DMR or M17 text from another radio, knob on: screen and sound back at once,
  the text is there. `rtxctl crash` shows `knob: step 1` and `step 2`.
- [ ] The same with the PTT pressed while the knob is off: nothing is sent.
- [ ] Knob off set back to Power off: the radio powers down as before.
- [x] FM with the PC's PTT (`47b795d8`): the PC's tone on the air, silence without
  audio (9 Hz deviation, 199 Hz with the tone), never the microphone.

### Scripts on the radio, `mduv3x0p` adbaa63f

- [x] Put, check (error with its line), start, stop, log, output, delete.
- [x] Refused: TX without permission, on a receive-only channel, out of
  433.05-434.79 MHz; pressing keys; changing `script_tx`.
- [x] A PTT of 8 s ended at 5 s, the longest set (433.5 MHz, 1 mW, silence).
- [x] An endless script and a second one in DMR, M17, YSF, FM: memory left,
  the radio answers.
- [x] Start at power-on: runs 6 s after the start.
- [ ] By hand: a key held at power-on keeps scripts from starting.
- [ ] By hand: Tools > Scripts on the screen, NOTIFY, BEEP and LED.
- [ ] `.starting` goes away after a minute and at a normal switch-off.
- [ ] The time limit in the modes other than FM.
- [x] DMR carrier against FM in one recording: within 0.1 kHz.

## 2027-01-01, SDR at 433.5 MHz, 1 mW

| What | Result |
|---|---|
| APRS message of another program (Dire Wolf's `gen_packets`) | dropped before: only packets to the destination APRS were taken, and those with uneven tones were lost. Now read, answered with `ack13`, a copy not shown twice |
| APRS packets as FX.25 (two sizes), IL2P | read and answered; IL2P with the old weak parity is not read |
| Digipeater | WIDE1-1 becomes `N0CALL*`, WIDE2-2 becomes `N0CALL*,WIDE2-1`, nothing without a path |
| Tone tail turned | 119 and 179 degrees at 88.5 Hz, level unchanged, until the carrier ends |
| Full watch | a call on a channel of the list heard and named; the PTT goes home first |
| Over report, profiles, shortcuts, zone by position, QR code, spectrum, battery page | OK |

Still to try of these: safe power on, power off when idle, night theme, boot
picture, satellite page outdoors, lone worker, compressor, read-only password,
quiet stations, MDC1200 emergency, SAME by county, waypoint rename, mesh to a
callsign, D-STAR and DMR voice after the tables were packed.
