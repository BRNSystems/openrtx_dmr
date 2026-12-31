<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Network tools

Menu > Tools > Ping and Packets heard (`CONFIG_NET_TOOLS`): basic
network tools used from the radio itself, by keypad and display (user,
2026-12-30). They use [IP over DMR](ip-over-dmr.md) or
[M17](ip-over-m17.md); radio N has the address
12.N. The PC is not involved.

## Ping

ICMP echo (RFC 792) to another station in a DMR or M17 channel.

- To: a DMR ID, or an address with `*` for the dot (12.35.55.253). Filled in
  when the channel's contact is a single station. Esc deletes, held it leaves.
- Pings 1, 4, 10 or 100; Bytes of data 0, 32, 100 or 472, which fills a
  packet. Enter changes them. Start (TX) begins, Stop ends.
- One ping at a time, once the channel was quiet in two looks 0.1 s apart. The
  time shown runs from the start of the transmission to the answer. After
  10 s it counts as lost; an answer later than that is ignored. The next ping
  follows 1 s after the result.
- An ICMP error about the ping ends its wait: "unreachable" or "time exceeded"
  instead of a time.
- Refused with a reason outside a DMR or M17 channel, without a DMR ID, on a
  channel for receiving only and with TX disabled. If that changes on the way, the
  series ends.

Answering is by the other end: a PC with `rtxctl.py tun` or USB Network, or
this firmware with Settings > DMR Extras > Answer pings (`dmr_ping_reply`),
off by default since it transmits by itself. It answers only pings to the own
ID, one at a time, within 5 s, and leaves it to the PC while USB Network is on.

## Packets heard

The last four data packets on the channel, to whomever, newest first:
from, to, what (ping, UDP or TCP port, other service) and length. Receives
only; the list begins when it is opened.

## Code

`protocols/data/dmr_icmp.h` the packets, `core/dmr_net.h` the series, the list
and the answers, `core/inet.h` the Internet checksum, now shared with
`dmr_udp` and `netcard`, `ui_nettools.c` the screens.

## Tests

`tests/unit/dmr_net.cpp`: a packet equal to one computed by a separate
program, every size, damage, lost, late and repeated answers, a busy channel,
TX off, errors of the way. `tests/unit/dmr_opmode.cpp`: through the DMR mode.

On the air at 433.5 MHz, 2026-12-31: pings of a pager in M17, 19 of 24 answered by
the radio; the radio's pings to the pager, 6 to 7 of 10. In DMR the radio sent its
pings, nobody was there to answer. Whether other makes of radios answer a ping is
unknown.
