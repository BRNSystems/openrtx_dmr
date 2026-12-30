<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# M17 Extras

Milestone M13. Three additions to the M17 mode: a destination book with
reflector commands, the bit error rate test (BERT) of the M17
specification, and a wait for a free channel before a text message. They
work on radios with the M17 modification and on stock radios through the
radio's modem (M9), because they sit above the demodulator and the
modulator.

## Behaviour

### Destinations

- Two lists, **reflectors** (a name and a module letter, A-Z) and
  **stations** (a callsign), up to 32 entries each.
- Picking an entry makes it the M17 destination (the `m17_dest` setting,
  the destination field of every LSF sent).
  - A station: its callsign.
  - A reflector: the name padded with spaces to eight characters, then the
    module letter, nine characters, for example `M17-USA A` or
    `M17-DE   B`. This is how hotspot gateways read a link request (M17
    gateway convention, not part of the M17 specification: verify on
    radio).
- Reflector commands, sent in the destination field of a short
  transmission:
  - **Link**: the reflector and module of the entry.
  - **Unlink**: `UNLINK`.
  - **Info**: `INFO`, the gateway answers which reflector it is linked to.
  - **Echo**: `ECHO`, the gateway plays back what was said.
- How a command is sent is a setting (`m17CmdSend`), since it is not
  decided:
  - **PTT** (default): the command is the destination of the next
    transmission only; the destination picked before comes back after it.
    Link then only picks the reflector.
  - **Now**: Link, Unlink and Info are sent at once as a short voice stream
    with silent frames: the LSF, then stream frames, then the EOT. Echo
    always waits for the PTT, as it needs speech.
- The length of a command sent at once is a setting (`m17CmdLength`): 6,
  12 or 25 stream frames (240 ms, 480 ms, 1 s; default 12). A gateway needs
  at least the LSF; the rest gives a slow one time to see it (verify on
  radio).
- A command is refused (and not sent) while TX is disabled or outside the
  M17 mode.
- **Save the last heard station**: the source callsign of the last valid
  M17 transmission received (the first extended callsign when there is
  one) is added to the stations list; nothing happens if it is already
  there or the list is full.
- Lists are kept in the file `/m17/dest.txt` on the flash file system
  (M11), one entry a line, so a PC can edit it with the file commands:
  `R <name> <module>` for a reflector, `S <callsign>` for a station.
  Unknown or malformed lines are skipped when read and dropped when the
  file is written again. Without a mounted file system the lists are
  empty and saving answers the file system's error.
- Callsigns and names are 1-9 characters of the M17 callsign alphabet
  (A-Z, 0-9, `-`, `/`, `.`), stored upper case; reflector names 1-8.

### BERT

- The M17 specification's bit error test: a transmission of a preamble
  of alternating -3, +3 symbols (inverted from the LSF preamble), then BERT
  frames until the end, then the EOT frame. No LSF.
- A BERT frame: sync word `0xDF55`, then 197 bits of a PRBS9 sequence
  (x^9 + x^5 + 1), the sequence continuing from frame to frame,
  convolutionally encoded as the other frames, punctured with the stream
  frames' P2 matrix to 368 bits, interleaved and decorrelated.
- Receive: the checker locks the PRBS9 on the received bits (18 correct
  bits in a row), then counts bits and bit errors after the FEC, plus the
  bits the Viterbi decoder corrected (channel errors). When more than a
  quarter of a frame's bits are wrong it locks again, as after a lost
  frame.
- The test page (M17 settings > BERT) shows lock, bits, errors, the BER
  after the FEC and the channel BER; ENTER clears the counters; `#`
  switches PTT between a voice and a BERT transmission. Leaving the page
  turns BERT off: in normal use the demodulator does not look for the
  BERT sync word.

### Channel-busy wait

- Before a text message (Packet Mode) is sent, the radio waits while the
  channel is busy: the demodulator is locked on M17, or the RSSI is above
  the squelch level.
- The longest wait is a setting (`m17BusyWait`): off, 2 s, 5 s (default),
  10 s. After it the message is sent anyway.

### Weak signals

The demodulator hands the level of each symbol to the frame decoder with the
frame (`Demodulator::getSymbols()`), and the Viterbi decoder weighs each bit by
it. Link setup, voice, packets and BERT use it; the sync word and the LICH do
not. Nothing changes on the air.

- A bit is fully sure one unit (a third of the outer symbols' level) away from
  its threshold. Less clipping was worse: FM noise comes in clicks.
- A voice frame with more than 10 sure bits corrected is dropped, and the one
  before it repeated; it was 15 bits when all of them counted alike.

Simulated with an ideal FM transmitter and a receiver 22 kHz wide, 600 voice
frames a step (`m17_fast_test "[.voicesweep]"`, `HARD=1` for the old way):

| Signal | Heard right, before | now | Heard wrong, before | now |
|---|---|---|---|---|
| 48 dBHz | 0.5 % | 9 % | 0.3 % | 5 % |
| 49 dBHz | 28 % | 70 % | 8 % | 8.5 % |
| 50 dBHz | 83 % | 97 % | 9 % | 1.5 % |
| 51 dBHz | 98 % | 99 % | 1 % | - |

That is about 1 dB. Not measured on the air.

## Interfaces

- `protocols/M17`: `Bert` (pattern generator and checker), BERT frame
  encode in `FrameEncoder`, decode in `FrameDecoder` (`FrameType::BERT`),
  the BERT sync word in `Demodulator` while enabled, the inverted
  preamble in `Modulator`. The demodulator only learns the sync word;
  framing and FEC stay in the decoder.
- `rtx/OpMode_M17`: BERT transmit and receive, command transmissions, the
  next-PTT destination, the busy wait. Configured through `rtxStatus`
  (UI-set fields); the counters are read with `rtx_getM17Bert()`.
- `core/m17_dest.h`: the lists, the file format, the destination text.
- UI: M17 settings gain Destinations, BERT, Cmd send, Cmd length and Busy
  wait.
- Host link 0x68 (`op u8`), see `MDUV380_HOSTLINK.md`; `rtxctl.py m17`.

## Settings

Appended to `settings_t`: `m17CmdSend` (1 bit), `m17CmdLength` (2 bits),
`m17BusyWait` (2 bits).

## Hardware facts

None new. The DB2OE fork's README ("Features of this fork", M17) lists
destinations, reflector commands and BERT as features; behaviour only.
BERT framing and the preamble follow the M17 specification (Physical and
Data Link layers, "BERT"): verify against the specification and a
reference receiver.

## Tests

Host: BERT pattern generator and checker (lock, counts, injected errors,
resync), BERT frame encode and decode round trip, through the Viterbi with
channel errors; destination parsing, formatting, adding, removing, file
round trip. Radio: ECHO and link via a hotspot or reflector; BERT between
two radios or against a reference transmitter.

## Isolation

`CONFIG_M17_DEST`, `CONFIG_M17_BERT`, `CONFIG_M17_BUSY_WAIT`; all three on
MD-UV3x0 and on Linux.
