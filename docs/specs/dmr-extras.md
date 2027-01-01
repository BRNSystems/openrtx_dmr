<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# DMR extras

Plan item 14, branch `dmr-extras`. Talker alias, call alert, radio check,
emergency and a colour code finder for the DMR mode of the MD-UV3x0
(HR_C6000). Everything that transmits is **off by default** and respects
`txDisable`. The mic gain per mode already exists (`fm_mic_gain` in
Settings > FM, `dmr_mic_gain` in Settings > DMR), nothing is added for it.

## Sources and what is verified

The ETSI documents are not in the tree and were not read for this work.
Clause numbers below are the ones the ETSI documents carry according to the
codebase (`protocols/data/dmr_data.c`) and to RadioFoundry
`docs/spec/dmr-voice.md`, `dmr-data.md`, `dmr-emergency.md` (commit
4f755642, https://github.com/RadioFoundry/RadioFoundry, read for values
only, nothing copied). Every layout is marked **verify on radio / on air**.

- ETSI TS 102 361-1: CSBK PDU 9.1.1 (octet 0: last block bit, protect flag,
  6-bit CSBKO; octet 1: FID; octets 2-9 data; octets 10-11 CRC), data types
  9.3.6, CRC masks B.3.12 (CSBK 0xA5A5, data header 0xCCCC), CRC-CCITT
  B.3.8, embedded signalling 9.1.6-ish (the chip does it).
- ETSI TS 102 361-2: full link control PDU and FLCO table 7.1.1.1, service
  options 7.2.1 (bit 7 emergency), talker alias 7.2 (FLCO 4-7), call alert,
  radio check and emergency alarm services.

## 1. Chip interface (HR_C6000, `dmr_UV3x0.cpp`)

No register is touched from the OpMode; `interfaces/dmr.h` gains:

| Function | What |
|---|---|
| `dmr_sendCsbk()` | one data burst of type 3 (CSBK), 12 octets in the LC/data registers, in the channel's timeslot, with the repeater wake-up as for data |
| `dmr_setTxExtras()` | the alias LCs (up to 4) and the emergency bit for the next voice calls |
| `dmr_popRxAlias()` | embedded talker alias LCs (FLCO 4-7, FID 0) with a good CRC, colour code and timeslot filtered |
| `dmrCallInfo.emergency` | service options bit 7 of the call's voice LC |
| `dmrCallInfo.seenColorCode/seenValid` | colour code of 4 of the last 8 good bursts, whatever the channel's; shown for 3 s |
| `dmrDataBlock.type == DMR_DATA_CSBK` | received CSBK bursts, in the data ring |

Assumptions, all **verify on radio** (the chip registers are not documented
in the tree for these):

- The LC registers (page 2, 0x00) read at a system interrupt hold the
  embedded LC of voice bursts too. Alias LCs and the emergency bit are only
  seen if so.
- The chip embeds the contents of the LC registers at the start of each
  voice superframe (`txSequence == 0`), as it takes the registers for the
  call header. The alias is sent by writing an alias LC there instead of the
  call's LC every other superframe after the first three
  (`ALIAS_LEAD_SUPERFRAMES`), so late entry finds the call's LC within two
  superframes. The terminator gets the call's LC again. Without alias and
  emergency nothing is written: the call is as before.
- A burst type 0x30 (`BURST_DATA(3)`, the one the repeater wake-up uses)
  sends the 12 octets as a CSBK; the CRC is written by us (octets 10-11), the
  chip may overwrite it.

## 2. Talker alias

Header (FLCO 4): after FLCO and FID, octet 2 holds the format (bits 7-6:
0 7-bit, 1 ISO 8-bit, 2 UTF-8, 3 UTF-16 big endian), the length in
characters (bits 5-1, 0-31) and, in bit 0, the first bit of text; octets 3-8
more text. Blocks 1-3 (FLCO 5-7): 7 octets of text each. 7-bit text is a bit
stream from bit 0 of the header's octet 2, 7 bits a character, MSB first; the
other formats start at octet 3. Padding is zero.

- Receive (`protocols/data/dmr_alias.c`): LCs in any order; a header with
  another format or length starts a new alias; text shown as far as the
  received LCs go; characters outside printable ASCII show as `?` (a UTF-8
  sequence or a surrogate pair is one). Reset at each new call. Shown on the
  caller line of the main screen: `<alias> <id>`.
- Send (setting `dmr_alias_tx`, **default off**): the callsign of the
  settings, ISO 8-bit, header plus the blocks it needs (a callsign fits the
  header alone). Rotation as in section 1.

### Position of the talker

GPS Info link control (FLCO 8, FID 0), ETSI TS 102 361-2 V2.4.1 7.1.1.3: 4
reserved bits, position error (3 bits), longitude (25) and latitude (24) in
steps of 360/2^25 degrees, two's complement.

- Receive (`protocols/data/dmr_gps_info.c`): during the call the second line
  shows the distance and direction in place of the colour code, or the locator
  without an own position. Zeros in both are taken as no position.
- Send (setting `dmr_position_tx`, **default off**): the GPS position, at most
  2 s old at the start of the call, as one more LC after the alias in the same
  rotation. Never the stored position, and nothing without a fix. The error is
  sent as not known.

## 3. Call alert, radio check (CSBK)

CSBK octets: `0x80 | CSBKO`, FID, octet 2, octet 3, first ID (4-6), second ID
(7-9), CRC. Opcodes and octet use are RadioFoundry `dmr-data.md` section 4
values (the ETSI opcode table is not in the tree): **verify on air**.

| Service | CSBKO | FID | Octet 3 | IDs 4-6 / 7-9 |
|---|---|---|---|---|
| call alert | 0x1F | 0x00 | 0 | alerted radio / caller |
| call alert ack | 0x20 | 0x00 | 0 | caller / alerted radio |
| radio check request | 0x24 | 0x10 | 0x00 | checker / checked radio |
| radio check answer | 0x24 | 0x10 | 0x80 | checker / checked radio |

Only the FID 0x10 radio check form is sent and read; the ETSI-form radio
check is not (its layout is an assumption in the source). Other bits of
octet 3 are another service and ignored.

Behaviour:

- Receive a call alert to us: message "Call alert from N" in the received
  messages (same path as the text messages), once per caller within 10 s.
  The acknowledgement is sent only with `dmr_call_alert_ack` (default off).
- Receive a radio check to us: message "Radio check from N", also once within
  10 s; each kind counts by itself, so an alarm is never hidden. The answer is
  sent only with `dmr_radio_check_reply` (default off).
- Send: key actions **Call alert** and **Radio check** (Settings >
  Accessibility > F1 short/long), to the channel's contact when it is a
  private call, else to the messenger's destination. Each is sent up
  to 3 times, 1.5 s apart, until the acknowledgement; the answer shows
  "Call alert answered by N". The radio check shows "Radio check: on air N".
- Our own CSBK repeated back by a repeater is ignored.

## 4. Colour code finder

Setting `dmr_cc_finder` (default off): the link layer receives any colour
code (as `dmr_cc_any`, following the colour code of 4 of the last 8 slots, as
simplex leaves noise in every other one) and the
main screen shows `DMR heard CCn (set CCm)` when a signal's colour code was
heard in the last 3 s and no call is shown. The chip reports the colour code
of every received burst (register 0x52), so the finder reads it rather than
trying 0-15 one after the other, which would need 16 slot times per
attempt on a signal that may be gone. Which radio-side filter drops
mismatched bursts is **verify on radio**; if register 0x52 is only valid on
matching bursts, a scan loop is the follow-up.

## Preamble of data

A radio that sleeps between calls misses a data header sent without notice.
Setting `dmr_preamble` (Settings > DMR Extras > Preamble, default Off): 2, 4, 8,
12, 16, 24 or 32 CSBKs of 60 ms each before a packet. ETSI TS 102 361-2
V2.4.1, 7.1.2.5: CSBKO 0x3D, FID 0, octet 2 bit 7 data follows, bit 6 for a
talkgroup, octet 3 the bursts still to come (preambles, header and blocks),
octets 4-9 target and source.

- Not before an answer, nor within 3 s of the last data sent or heard: a
  receiver stays awake that long, and file transfers do not get slower.
- With Off, or without memory for it (12 bytes each), the packet starts with
  its header as before.
- Received ones are ignored.

**Verify on air** against a radio of another make.

## 5. Emergency

Setting `dmr_emergency`: Off (default) | Alarm | Alarm+calls. The key action
**Emergency** (F1) toggles it; with Off it does nothing.

- Alarm: the alarm CSBK (CSBKO 0x27, FID 0x10, octet 2 bit 7 set when the
  target is a radio, IDs: target / our ID), to the channel's talkgroup or
  private contact, 3 times 1 s apart. No acknowledgement is awaited.
- Alarm+calls: also every voice call carries service options bit 7 (header,
  embedded LC, terminator) until the key action is used again.
- Receive: an alarm to us, to all call, to the channel's target or to a
  talkgroup of the RX group shows "EMERGENCY alarm N" in the messages, once
  per source within 10 s. A voice call with the emergency bit shows
  "EMERGENCY call N" once per call and the main screen line becomes
  `EMERGENCY TG ...` in the warning colour.
- The emergency state is not saved: a reboot ends it.

## 6. Settings (appended)

`dmr_alias_tx`, `dmr_radio_check_reply`, `dmr_call_alert_ack`,
`dmr_emergency`, `dmr_cc_finder` (and `dmr_data_ack`, see
[ip-over-dmr.md](ip-over-dmr.md)), in `settings_t` after `themeCustom`, in
Settings > DMR Extras. New key actions Call alert, Radio check, Emergency are
appended to `enum keyAction`.

## 7. Tests

`tests/unit/dmr_alias.cpp`, `tests/unit/dmr_signal.cpp` (Catch2): alias
encode/decode in the four formats, block order, restart; CSBK layouts, round
trips, CRC, rejects. The 7-bit vector is packed by hand from the layout; no
captured vectors exist in the tree.

## 8. TX approval list

Each transmits and needs approval on the radio, with a dummy load first:

1. Talker alias in voice calls (`dmr_alias_tx` on, PTT).
2. Call alert send (key action) and its acknowledgement (`dmr_call_alert_ack`).
3. Radio check send (key action) and its answer (`dmr_radio_check_reply`).
4. Emergency alarm CSBK and the emergency bit in calls (`dmr_emergency`).
