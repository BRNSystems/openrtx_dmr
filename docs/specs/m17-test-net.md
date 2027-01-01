<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# M17 test network on Linux

Radios without hardware, which exchange IP over M17 as the real ones do
([ip-over-m17.md](ip-over-m17.md)): web pages, ping, login. Either all on one
PC over a simulated channel, or one of them on the air with a USRP.

```
PC - TAP - m17_net_tool - m17_air.py sim  - m17_net_tool - web pages
PC - TAP - m17_net_tool - m17_air.py usrp - air - a real radio
```

- `m17_net_tool` is a radio: the firmware's rtx thread, M17 mode, modulator,
  demodulator, network services and USB Network. Only the audio streams, the
  UI thread and the configuration are its own.
- `scripts/m17_air.py` is the channel. `sim` modulates FM, adds noise and the
  other radios, filters and demodulates: collisions and weak signals do what
  they do on the air. No fading, no frequency error, no overdriven stage.

## All on one PC

```
scripts/devcontainer.sh sh -c "cd $PWD && meson compile -C build_linux m17_net_tool"
scripts/m17_net_check.py                # the checks, about a minute
scripts/m17_net_check.py --cnr 14       # a weak signal; also --confirmed
scripts/m17_net_check.py --shell        # a shell with the radio at 12.18.214.135
```

No root: it runs in a network namespace. NumPy, curl, ip and ping are needed.

## With a USRP and a real radio

The radio: M17, 433.5 MHz, its DMR ID set, services by radio on
([net-services.md](net-services.md)). N is its ID, M another one for the PC.

```
# PC with the USRP, in scripts/
python3 m17_air.py usrp --freq 433.5e6 --tx
# this PC, if that is another one
ssh -N -L 17017:127.0.0.1:17017 user@host
mkdir -p /tmp/m17
sudo ip tuntap add radio0 mode tap user $USER
build_linux/m17_net_tool -s /tmp/m17 -i M -c CALLSIGN -t radio0 &
sudo ip addr add 12.M/8 dev radio0
sudo ip link set radio0 mtu 500 up
curl http://12.N/radio/
```

`m17_net_tool` prints its address 12.M. The route 12.0.0.0/8 hides that part of
the internet while the device is up: give the address as `/32` and add
`ip route add 12.N dev radio0` if that matters.

- Without `--tx` it only receives. It refuses frequencies outside the bands of
  `sdr_test.py` and cuts a transmission after 20 s. Who may transmit there, and
  with what power, is for the operator to know. `--gain` starts low.
- The channel listens on 127.0.0.1 only: who reaches the port can transmit.
- The level shown is not calibrated. The tool takes the channel as busy above
  -112 dBm: adapt `--level-offset` so that the empty channel is below.

## Connection of the two

TCP, port 17017. Header of 8 bytes, little endian, then the samples, 16 bit:

| Byte | Content |
|---|---|
| 0 | 1: baseband, 2: end of transmission, 3: end at once |
| 2-3 | number of samples |
| 4-5 | to the radio: level in dBm |

- To the radio: 480 samples at 24 kHz every 20 ms, 1.25 steps for 1 Hz. These
  blocks are its clock.
- From the radio: 48 kHz, 21837 steps for 2400 Hz, at most 120 ms ahead.
- `CONFIG_M17_TX_STREAM` makes the modulator of the Linux build send to an
  audio stream instead of `/tmp/m17_output.raw`.

## Tests

2027-01-01, simulated, all checks of `m17_net_check.py` passed at 25 dB, at
25 dB with confirmed packets, and at 14 dB. At 25 dB: ping 1.0 s, 1.4 s
confirmed; status.json 5 s; the start page (1.3 kB) 14 s; a page with login
14 s.

The USRP part ran against a stand-in for the `uhd` module: the packets sent
were decoded by `m17_replay_tool`. **Not tested**: a real USRP, a real radio,
faster frames (`m17-fast.md`).
