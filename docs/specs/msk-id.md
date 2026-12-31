<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# MDC1200 and FleetSync Caller ID

Analog Motorola and Kenwood radios can send the ID of the radio as a short
burst of data at PTT press or release. In FM the radio shows it.

## Behaviour
Setting `fm_data_id` (Settings > Selcall > Data IDs): Off (default), MDC1200,
FleetSync, Both. The ID is shown and logged as the 5-tone one
([selcall.md](selcall.md)), and works beside it:

- MDC1200: the unit ID, four hexadecimal digits, of a PTT ID or an emergency.
  Other operations (radio check, call alert, ...) are ignored: their ID may be
  that of the radio called.
- An MDC1200 emergency is shown as `1234 EMERG` in the colour of warnings, with
  six tones, and stands so in the log and for the scripts (event `caller`). The
  ID the same radio sends at the end of the over does not replace it. It is only
  shown: the radio does not answer or send anything.
- FleetSync: fleet and unit, `100-1234`, of any packet with a sender.

Sending the own MDC1200 ID, in the same menu:

- `mdc_tx` (Send MDC1200): Off (default), PTT press, PTT release, Both.
- `mdc_id` (MDC1200 ID): four digits, read as a hexadecimal number. Nothing is
  sent without one or with 0000. An ID with the letters A to F can be
  received but not set.
- `mdc_delay` (MDC1200 delay): 100 (default), 200, 400 or 800 ms of silence
  before the ID at press, for receivers and repeaters to open.

At press the carrier comes up, then the delay and the ID (167 ms), then the
5-tone ID if that is on, then the microphone; letting go of the PTT does not
cut it. At release the ID comes before the 5-tone ID, the roger beep and the
tone tail; PTT again cuts it. The TX timer and TX inhibit end it at once. It
is not sent with recordings or when the VOX of the USB sound card keys.

Not built: sending FleetSync (no source says which command is the PTT ID, and
a wrong one may do something else in a radio of a fleet), sending an
emergency, FleetSync II, 2400
baud, messages.

## Sources
Facts only, no code taken:

- GopherTrunk `docs/mdc1200.md` and `docs/fleetsync.md` (Apache-2.0, prose;
  its authors verified both against radios on the air).
- `fsync-mdc1200-decode` (GPL-2.0-or-later, Matthew Kaufman) for the
  positions of the parity bits, the interleaver's direction and the FleetSync
  fields.
- The check bits of FleetSync are those of a codeword of MPT 1327.

## Signal
1200 baud MSK, one cycle of 1200 Hz or one and a half of 1800 Hz a bit, the
phase going on.

| | MDC1200 | FleetSync |
|---|---|---|
| 1800 Hz | this bit differs from the last | 0 |
| Before the sync word | 0x55 bytes | 0xAA bytes |
| Sync word | 07 09 2A 44 6F | 23 EB |
| After it | 112 bits | blocks of 64 bits |

**MDC1200 packet.** 7 bytes, lowest bit first: operation, argument, unit ID
(high byte first), CRC (low byte first), zero. The CRC is the CCITT one,
reflected, initial value 0, inverted, over the first four. 7 bytes of parity
follow: bit n is the XOR of the data bits n, n-2, n-5 and n-6. Bit n of the
112 is sent at place `(n mod 7) * 16 + n / 7`. PTT ID is operation 0x01, with
argument 0x80 at press and 0 at release; emergency is 0x00.

**FleetSync block.** Highest bit first: command, sub-command, fleet less 99,
unit less 999 (12 bits), unit called less 999 (12 bits), 15 bits of CRC
(polynomial 0x6815, last bit inverted), even parity. Sub-command 0x42 is a
text message, which has more blocks.

## Receiver
- `MskDemodulator`: matched filter (half a cosine over two bits, 13 taps)
  and a shift by 1200 Hz. At the end of a bit the phase is then either that
  of the bit before (1200 Hz) or the opposite (1800 Hz).
- `MskFrameSync`: correlates the last 40 or 32 bits with the sync word. A
  match over 0.4 of the possible one gives the bit clock and the phase; the
  bits after it are read against that phase. An error so stays one error, and
  the majority of its four parity bits corrects it (MDC1200).
- `MskIdDecoder`: both formats, to text. `core/fm_rxid` feeds it.

## Sender
`MskModulator` makes the audio at 8 kHz, `core/mdc_tx` the burst: the delay, 6
bytes of 0x55, sync word, packet, 60 ms of silence for the output buffers. It
is a source of the audio loop (`core/audio_loop.h`), so the over goes through
the MCU (as with `rec_fm_tx`) from its start: the radio takes the line input
and the microphone follows through the loop. The HR_C6000 pre-emphasises it
as the voice. The amplitude, 8000 of 32767, gives a deviation nobody measured:
**verify on radio**.

## Tests
`tests/unit/msk_id.cpp`: with noise as strong as the signal in 4 kHz, at
least 95 of 100 MDC1200 packets are read, with 4 dB less noise 90 of 100
FleetSync ones; the clock up to 0.08 % off; nothing found in a minute of
noise. The hidden test `[.write]` writes audio for another decoder:
`fsync-mdc1200-decode` reads the packets of both formats made here, and the
burst of `core/mdc_tx`. `tests/unit/fm_tail.cpp`: the order of an over with
IDs, PTT let go or pressed again, inhibit, timer, VOX.

On the radio: both decoders and the 5-tone one run beside a USB sound
recording without a gap. **Verify on radio:** an ID from a real Motorola or
Kenwood radio.

## Cost
2.6 KB of heap more than the 5-tone IDs alone (measured, 10.4 KB for all
with the audio loop) while on in FM; 32 bytes of static RAM, 2.7 KB of
flash.
