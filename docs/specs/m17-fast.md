<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Fast packet frames in M17

IP packets in [M17](ip-over-m17.md) with up to five times the data in a frame
(`CONFIG_M17_FAST`; user, 2026-12-30). **Of our own and experimental: only this
firmware reads them. Not tried on the air.**

## Behaviour

- Settings > M17 > IP Speed (`m17_speed`): M17 (default), 1.3x to 5x, Auto. For IP
  packets sent: USB Network, `rtxctl.py tun`, ping, file transfer. Texts and
  voice stay as M17 has them. Received at any speed, whatever the setting.
- Settings > M17 > Preamble (`m17_preamble`): 160 ms (default), 80 or 40 ms,
  for every packet sent, texts too.
- With a fast speed, packets of USB Network that wait follow each other in one
  transmission, up to about two seconds of them.
- Needs the hardware modification: not through the radio's own modem, which has
  one symbol rate. There packets go out as M17 has them.

### Auto

The setting IP Speed has a last choice, Auto (`m17_speed` 7). It needs answers,
so it works with [confirmed packets](ip-over-m17.md) to one radio. Up to four
radios are remembered, each for two minutes after its last answer.

- The first packet goes at the speed of M17. After two packets in a row without
  a lost frame the next speed is tried.
- If more than a quarter of the frames of a trial are lost, the old speed comes
  back, and twice as many packets go before the next trial, up to 64. That one
  passes over a speed: a radio may fail at eight levels and still pass more
  symbols of four.
- At a speed in use, more than a quarter lost means one speed down; nothing
  received, back to that of M17.
- A packet at a fast speed gets two transmissions, then it starts anew at the
  slower one. If only the answers were lost, the other side gets it twice.
- Packets without an answer go at the speed that last worked with that radio,
  those to talkgroups at that of M17.

Code: `protocols/M17/SpeedControl.hpp`; test `M17_speed.cpp`, with channels that
pass only some speeds. Not tested on the air.

## Speeds

Frames stay 40 ms long and begin with the packet sync word.

| Setting | Symbols/s | Levels | Bytes a frame | Bytes/s in frames | Signal needed, against M17 |
|---|---|---|---|---|---|
| M17 | 4800 | 4 | 25 | 625 | - |
| 1.3x | 4800 | 4 | 33 | 825 | 0 dB |
| 2x | 4800 | 8 | 50 | 1250 | +2 dB |
| 2.6x | 9600 | 4 | 66 | 1650 | +4 dB |
| 3.3x | 12000 | 4 | 83 | 2075 | +6 dB |
| 4x | 9600 | 8 | 100 | 2500 | +10 dB |
| 5x | 12000 | 8 | 126 | 3150 | +13 dB |

The last column is simulated: an ideal FM transmitter and a receiver 22 kHz
wide, where about 95 % of packets of 200 bytes arrive
(`m17_fast_test "[.sweep]"`, 20 packets a step of 1 dB). A real radio adds its
own errors, most of all to eight levels and to 12000 symbols/s. All speeds and
M17 itself are decoded by how sure each bit is.

One packet of 500 bytes, calculated, with 50 ms of switching on, link setup and
end frame: M17 with a preamble of 160 ms 1.13 s; 2.6x with 40 ms 0.49 s; 5x with
40 ms 0.33 s.

## On the air

- The link setup frame is one of M17. Bits 12 to 15 of its TYPE field are 8 plus
  the number of the speed, 1 to 6. Version 3.0.0 (draft) of the specification
  calls them Payload and keeps 4 to 14 in reserve (table 3.2), before that they
  were always 0. Another radio should therefore ignore the packet; if it tries,
  the CRC fails.
- A frame has the bytes of the packet, then one byte: bit 7 set in the last
  frame of the packet, below it the number of the frame, or in the last one the
  number of bytes used.
- Coded with the convolutional code of M17 and four zero bits of tail, of six
  bits the third and the sixth left out: rate 3/4. Bits left over in the frame
  are what the coder gives for more zeros.
- Coded bit i goes to place 211 i modulo the number of bits, then the M17
  randomizing sequence is applied, repeated as needed.
- Symbols, first bit first: 00 +1, 01 +3, 10 -1, 11 -3 of 3; with three bits 000
  +1, 001 +3, 011 +5, 010 +7, 1xx the same negative, of 7. The outer symbols
  have the deviation of those of M17, 2.4 kHz.
- Pulses: root raised cosine, roll-off 0.5, for the symbol rate used. At 4800
  symbols/s symbols are where M17 has them, 184 of them. Above, 364 or 455 of
  them begin 1.5 M17 symbols after the last of the sync word, so that neither
  disturbs the other.

99 % of the power is within 8 kHz at 4800, 10 kHz at 9600 and about 11 kHz at
12000 symbols/s (simulated; the last one estimated from a higher deviation).
All fit a channel of 25 kHz.

## Reception

The M17 demodulator finds the link setup frame and the sync words. From then on
it keeps its timing, which the other symbols would upset. For each frame
`FastShaper::find()` takes the samples as they were before the filters (the one
against DC alone blurs eight levels), tries the time in steps of an eighth of a
sample, and fits level and offset to the symbols.

About 16 KB of heap while in M17 (42 KB stay free), 5 KB of flash.

Processor time on the MD-UV390 for a frame of 40 ms, besides that of the M17
demodulator: at 5x 22 ms for the first frame and 17 ms for the next ones, at 2x
18 and 11 ms. From steps timed on the radio with frames made there (2026-12-30),
1.0 ms for each time tried at 4800 and 1.44 ms at 12000 symbols/s, and 2 to 9 ms
of decoding. For the coarse steps every second symbol will do above 4800
symbols/s: the same packets arrive in the simulation. With fewer, 4x lost
0.4 dB; at 2x already half of them lose 0.8 dB.

## Code

`core/m17_speed.h` the speeds, `protocols/M17/FastFormat.hpp` their numbers,
`FastCodec.hpp` bytes to symbols and back, `FastShaper.hpp` symbols to baseband
and back, `Demodulator::getFrameBaseband()`, `Modulator::sendFastFrame()`,
`OpMode_M17::fastFrame()`, `netbridge_takeNext()`.

## Tests

`tests/unit/M17_fast.cpp`: coding with errors, packets of 1 to 800 bytes through
the M17 demodulator, a noisy FM channel, each at every speed. Emulator: ping and
answer between two at 2.6x and 5x.

**Not tested**: on the air; a whole reception on the radio, with the M17
demodulator running at the same time.

## Open

- Whether transmitter and discriminator pass 9600 and 12000 symbols/s: the first
  thing to measure, with an SDR. If not, 1.3x and 2x remain.
- More deviation: 3.5 instead of 2.4 kHz would gain 2 to 4 dB for the wide ones
  (simulated). The baseband is at full scale already, so it has to come from the
  radio chip.
- Wider than 25 kHz: the AT1846S driver has 12.5 and 25 kHz only, and no source
  for more is known.
- Time besides the frames: 50 ms before the transmitter is on. After a
  transmission the USB network listens for 0.2 to 0.4 s before the next; on a
  channel quiet for longer it sends at once, after a last look.
