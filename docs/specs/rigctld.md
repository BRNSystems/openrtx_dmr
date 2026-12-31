<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Control through rigctld

## Behaviour
`scripts/rtxctl_rigctld.py` listens on TCP 127.0.0.1:4532 and answers the
network protocol of Hamlib's rigctld, for any number of programs at once. It
drives the radio with commands the host link has already; the firmware does not
change.

## Sources
- The manual page
  [rigctld(1)](https://manpages.debian.org/unstable/libhamlib-utils/rigctld.1.en.html):
  commands, tokens, default and extended responses.
- The [API manual](https://hamlib.sourceforge.net/manuals/4.3/group__rig.html): error
  numbers, bits of modes, VFOs and levels.
- The answers of the installed `rigctld -m 1` (its dummy radio), seen from
  outside, for what the manual page leaves open: the lines of `dump_state`, the
  names of the values in extended responses, `chk_vfo` without `RPRT`. Hamlib's
  source was not read.

## Commands

| Command | On the radio |
|---|---|
| `F` `f` | RX frequency; without split also the TX frequency |
| `M` `m` | `FM`; `PKTFM` is every other mode. Setting `PKTFM` keeps such a mode, and from FM picks APRS. Passband up to 12500 is 12.5 kHz, above 25 kHz, 0 and -1 leave it |
| `V` `v` | `VFOA`, `VFOB`: the sides A and B |
| `S` `s` `I` `i` `K` `k` `X` `x` | split: RX and TX frequency of the side shown. The mode of both is the same: another one is `RPRT -9` |
| `T` `t` | PTT; `t` tells if the radio really transmits |
| `l STRENGTH` | dB over S9, S9 = -93 dBm |
| `\get_dcd` | signal over the squelch level |
| `\chk_vfo` `\dump_state` `\get_powerstat` `\get_lock_mode` `_` `q` | fixed answers |

`dump_state` has version 0 of the layout, which ends with the masks of the
parameters. The commands of the manual page that the radio has nothing for answer
`RPRT -11`, unknown ones and bad values `-1`, a bad VFO `-16`, no answer from the
radio `-5`, a lost port `-6`, a refusal `-9`.

## PTT
- Refused with `RPRT -9` unless started with `--allow-ptt`.
- It is `HOSTLINK_CMD_PTT`: the OpModes treat it as the PTT key, with TX
  disabled, the busy channel lock and the TX timer. The radio does not say why it
  stays silent, so the script waits 1.5 s for the transmission, else lets go and
  answers `-9`.
- Repeated twice a second; the radio lets go 2 s after the last one. Released when
  the program that keyed disconnects, after `--tx-limit` (180 s), and at the end.

## Edge cases
- With a [converter](converter.md) offset on the radio, programs see and set the
  frequency the radio shows.
- The radio takes a setting over after it has answered: the script waits up to
  0.6 s until the status shows it, so a program that reads back sees its value.
- `V VFOB` works on a main screen only, `-9` elsewhere.

## Tests
`scripts/test_rtxctl_rigctld.py`, with a fake radio. By hand
`rigctl -m 2 -r 127.0.0.1:4532` against the emulator.
