<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Networking

[Back to the guide](README.md)

The radio can carry data packets of the internet protocol (IP) over DMR and M17,
and can be a network card for a PC. This is slow: about 200 bytes a second in
DMR. It is good for short messages, status reports and tests, not for web pages.

It was tested between simulated radios. **On the air it is untested.** The
network connection between a Linux PC and the radio was tested on a real radio.
Windows and macOS were not tried.

To be added: network services of the radio itself, such as a web server.

## Addresses

A radio with the DMR ID N has the address **12.N**, the ID written as three
numbers. Example: ID 1234567 is 12.18.214.135.

| Address | Who |
|---|---|
| 12.x.x.x | the radio, or its PC, with that DMR ID |
| 12.255.255.1 | your own radio, seen from the PC on its USB cable |
| 12.255.255.2 | the PC, while the radio has no DMR ID |
| 225.x.x.x | a talkgroup, in M17 |

To calculate it: ID / 65536 is the first number, the rest / 256 the second, what
is left the third. While the radio is connected, real internet addresses that
start with 12 cannot be reached from that PC.

In M17 the DMR ID is used too. A callsign cannot be made into an address.

## USB Network

**Menu > USB Network** makes the radio a network card for the PC. The PC gets its
address by itself.

1. Set the DMR ID.
2. Choose a DMR or M17 channel on which data is allowed. Set the lowest power
   that works.
3. Open **USB Network** on the radio.
4. On the PC: `ping 12.255.255.1`. Your own radio answers. Nothing is
   transmitted.
5. To send to other stations turn on **Settings > DMR Extras > USB net TX**. This
   also counts for M17. **Every packet to a 12.x.x.x address is then
   transmitted.** *Confirmed* asks the other radio to acknowledge.

If the other radio saves battery by sleeping between calls, set **Settings > DMR
Extras > Preamble** to 8 or more: these bursts keep it awake for the packet.
Texts and files sent in DMR use it too.

Rules of the radio:

- It waits up to 10 s for a quiet channel, then drops the packet.
- Six packets wait at most. The largest packet has 500 bytes.
- Broadcasts and packets to talkgroups are not sent.
- The PC gets no gateway and no name server, so its internet stays as it was.

**Back** returns to the serial port.

### Commands over the network

`rtxctl.py` works in this mode too. Say `--port udp`:

```
scripts/rtxctl.py --port udp status
```

It has **no password** at present. The radio takes such commands only from the
USB cable, never from the air. But every program on that PC, and every computer
to which that PC forwards packets, could control the radio and make it transmit.

## What reaches what

"Control" is the full set of commands of `rtxctl.py`: settings, files, codeplug,
keys, screenshots, PTT, scripts.

| | Control | Files | Texts | IP packets |
|---|---|---|---|---|
| USB serial port | yes | yes | send, read | through `rtxctl.py tun` |
| UDP over USB Network | yes | yes | send, read | the PC is on the network itself |
| USB Files (MTP) | no | yes | no | no |
| DMR channel | **no** | [file transfer](messages.md#files-between-two-radios) only | DMR texts, not over IP | yes |
| M17 channel, modified radios | **no** | file transfer only | M17 texts, not over IP | yes |
| APRS, RTTY, POCSAG, mesh | **no** | no | yes | no |
| KISS | no | no | APRS frames | no |
| Script on the radio | [allowed commands](scripts.md#commands) only | send one by file transfer | send, react | no |

So **nobody can control your radio over the air**. What others can make the radio
do is limited to this, each with its own setting that is off as delivered:

- answer a ping, a data packet, a radio check, a call alert or an APRS message,
- receive a file into `/inbox`,
- relay an APRS or mesh packet,
- trigger one of your scripts with a message, if you wrote it to do so.

None of these modes proves who the sender is, and nothing is encrypted.

## Ping and Packets heard

**Menu > Tools > Ping** tests a link without a PC. Type the DMR ID or the address
(`*` is the dot), choose the number of pings and their size, then **Start (TX)**.
The channel must be DMR or M17. After 10 s without an answer a ping counts as
lost.

The other end answers if it is

- a radio with **Settings > DMR Extras > Answer pings: On**, or
- a PC with USB Network or `rtxctl.py tun`, with sending allowed there.

**Packets heard** lists the last four data packets on the channel, from and to
anybody. It only receives.

## rtxctl.py tun

The same network through the serial port, on Linux only. It needs `sudo` because
it makes a network interface.

```
sudo scripts/rtxctl.py tun --rx-only
sudo scripts/rtxctl.py tun --group 91
```

- Without `--rx-only` every packet to 12.x.x.x is transmitted.
- `--group 91` also sends packets for 12.0.0.91 to the talkgroup 91.
- `--confirmed` asks for acknowledgements, `--rate` sets the coding.
- The interface is `dmr0`. End it with Ctrl-C.

## M17 speeds

**Settings > M17 > IP Speed** sends packets 1.3 to 5 times faster, or picks the
speed by itself (Auto, needs confirmed packets). **Only this firmware reads
them**, and they were not tried on the air. Leave it at M17 for other radios.

## KISS, for APRS programs

Programs such as Xastir, Direwolf's tools or APRSdroid can use the radio as an
APRS modem.

```
scripts/rtxctl.py kiss --aprs
```

This prints the name of a serial port and opens the network port 8001 on this PC.
Enter one of them in the program as a KISS device. `--aprs` switches the radio
to APRS.

- **Settings > APRS > KISS serial: On** lets a program use the radio's own serial
  port directly, without `rtxctl.py`.
- The program can transmit only if **KISS TX** is on.
- Only APRS frames (UI frames) are carried, no connected packet radio.

## Quick test without a second radio

1. `ping 12.255.255.1` in USB Network: the cable side works.
2. **Packets heard** on a busy data channel: receiving works.
3. A ping to a second station, or a second radio, is the only test of the air
   side. Use an antenna or a dummy load, the lowest power, and a frequency where
   you may send.
