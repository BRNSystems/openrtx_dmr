<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Packet at 4800 baud

The APRS mode at four times the speed: IL2P packets
([aprs-fec.md](aprs-fec.md)) as two level FSK in place of tones.

## Behaviour
- `aprs_4800`, Settings > APRS > Speed: 1200 baud (default), 4800 baud. It is for
  sending and receiving: APRS at 1200 baud is not heard meanwhile.
- All of the APRS mode works over it: messages, positions, digipeater, KISS,
  games. Error correction has no effect, every packet is IL2P.
- Only with the audio modification (`CONFIG_PACKET_FAST`).

## Does the audio path carry it
Yes, by what it carries already, in theory: the ADC takes the discriminator at
24 kHz, 5 samples a bit. The same input receives radiosondes, 4800 baud GFSK,
and FLEX at 3200 symbols/s. To send, the line input of the HR_C6000 passes M17,
4800 symbols/s. Not measured with this signal.

9600 baud would leave 2.5 samples a bit and needs 4.8 kHz of the input, which
was never measured: left out.

## Signal
From the IL2P specification, draft v0.6, "FM Frequency Shift Keying Symbol
Map": a 1 is the higher frequency, no differential coding, alternating bits as
preamble, a receiver has to take both polarities. It does not give a deviation:

| | |
|---|---|
| Bit rate | 4800 |
| Deviation | 2400 Hz, for a 12.5 kHz channel: our choice |
| Edges | straight slopes over 0.6 of a bit |
| Preamble | 150 bytes, 250 ms: our choice |

The transmitter needs a response flat to 0 Hz, as for POCSAG, so its modulation
balance, compensation and polarity are used (`CONFIG_POCSAG_TX_*`), with the
amplitude scaled from 4400 to 2400 Hz. The carrier offset is that of the APRS
mode.

## Receiver
`FskSlicer`, taken out of the RS41 receiver: correlation with the sync word
over 24 bits gives clock, levels and polarity; the levels then follow the
signal. Noise passes a correlation of 24 bits several times a second, and while
it is taken for a packet a real one is missed: so at most one of the bits may
be wrong, as the specification has it. The clock is not corrected within a
packet: 3056 bits at 20 ppm are 0.06 of a bit.

## The older, weaker parity
IL2P until draft v0.5 had a second level of correction with fewer parity bytes
("Baseline FEC"), still a setting of some programs. Draft v0.6 removed it, and
the older drafts are no longer at the address of the specification. How many
bytes there are to a block is thus in no description at hand, only in the code
of decoders, which is not read here. Packets sent that way are not received.
