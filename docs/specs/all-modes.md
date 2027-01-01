<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Receive all modes on a channel

One setting that makes the radio find out which mode is on the channel and
receive it. For radios with the audio modification, as the sync words are
looked for in the raw FM signal. Our own design; the sync words are those of
the specs of each mode in this directory and of ETSI TS 102 361-1, table 9.2.

State: all modes found and received on the air (2027-01-01, 433.5 MHz).

## Behaviour

- **Settings > All modes > Receive all** (`rx_all`, off). It works on top of a
  channel in FM, DMR, DMR2, M17, System Fusion, NXDN, D-STAR or P25: that mode
  stays the one of the channel, its *home* mode.
- While nothing is received the radio *searches*. A digital mode found is
  tuned and received by its own receiver, as if the channel had that mode. A
  signal in which nothing is found for `rx_all_fm` (off, 0.5, **1**, 2 s) is
  played as FM.
- After a digital over the mode stays for `rx_all_hold` (1, **3**, 5, 10 s).
  After FM the search starts at once, but the next signal is FM already after
  0.3 s within this time.
- **The PTT, messages, recordings and everything else are sent in the home
  mode.** While another mode is received, a flag in the rtx status blocks every
  transmission; the PTT first changes the mode back, then transmits. Nothing
  past `txDisable`, the band limits or the switches of the modes.
- After a transmission the home mode stays for the hold time, after a message
  for 30 s, as its acknowledgement and repeats need it.
- In a mode that is not the home mode the filters are open: any colour code,
  timeslot, talkgroup, CAN and RAN, and no CTCSS. In the home mode they are
  those of the channel.
- A mode that hears nothing in a signal for 3 s is given up. Found again in the
  same signal, it is right: a repeater without a call. FM that hears nothing,
  because of another tone, is not tried again in that signal.

It rests, in the home mode, while the VOX, **USB TX: by itself**, dual watch or
the parrot is on, and during a scan, a satellite pass, a tone search, a file
transfer, a game, the bit error test, USB Network, a fox hunt or an emergency.

## The detector (`protocols/ModeDetector`)

The signal at 24 kHz goes through a low pass of 2640 Hz. At every second sample
the last symbols are compared with each sync word by the normalised
correlation, which does not depend on level, offset and, squared, on polarity.

| Mode | Sync word | Alone enough |
|---|---|---|
| DMR | 24 symbols: base, mobile, direct slot 1 and 2. Voice is data inverted | yes, 0.80 |
| P25 | 24 symbols | yes, 0.80 |
| D-STAR | 24 bits: start, and the data sync every 420 ms | yes, 0.80 |
| System Fusion | 20 symbols | yes, 0.84 |
| NXDN 4800, 9600 | 10 symbols, every 80 or 40 ms | 3 in a row, 0.80 |
| M17 | 8 symbols, every 40 ms | 4 in a row, 0.85 |

The short ones turn up in noise several times a second, so they have to repeat
with the frame, one missing allowed. A sync word of M17 that also comes half a
frame apart, as in the silence of D-STAR, or on the frames of NXDN at 9600
bit/s, does not count.

In two simulated hours of plain noise it was wrong 6 times. Each costs 3 s of
search, and no sound, as the receiver of the mode checks its own codes.

Cost: 6.5 kB of heap while searching, none when the setting is off. About a
fifth of the processor, estimated from the number of operations, not measured.

## Parts

| File | What |
|---|---|
| `protocols/ModeDetector` | samples to modes |
| `core/rx_all.[ch]` | which mode to tune and when, no hardware |
| `rtx/OpMode_Detect` | the search: `OPMODE_DETECT`, never that of a channel |
| `rtx/all_modes` | settings, what the radio does, filters |
| `rtx/rtx.cpp` | takes the configuration of the UI again at each change |
| `ui_rx_all.c` | settings page, line of the main screen |

Flag: `CONFIG_RX_ALL`. The host link and scripts change the three settings as
any other; the status says ALL while it searches, else the mode in use.

## Edge cases

- The first 0.1 to 0.5 s of an over are lost in the search, and the start of
  the call with it. The caller is shown once the mode repeats it, as after
  joining late in the mode itself.
- M17 packets (texts) are short: one sent to a searching radio is over before
  it is found. The same for single DMR data.
- A DMR text or a call with another tool in the home mode needs that mode: for
  those who wait for messages this setting is the wrong choice.
- The recording of the USB sound card stops at each change of the mode.

## Tests

`tests/unit/mode_detector.cpp`: signals of every mode, joined late, with
frequency and clock errors, both polarities, in noise; noise and tones alone.
`tests/unit/rx_all.cpp`: the decisions. `tests/unit/all_modes.cpp`: the
configuration, TX block, messages, M17 commands, pauses.

## Open

- On the air: everything. First the discriminator path in `OPMODE_DETECT`, then
  one signal of each mode from the SDR, then the PTT during a call.
- Thresholds with weak signals of a real receiver.
