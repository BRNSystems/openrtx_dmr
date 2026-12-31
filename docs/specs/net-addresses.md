<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Who has which address

A radio and the PC on its USB cable share one DMR ID, so on the air they are
one address, 12.ID ([addresses](net-services.md#addresses)). While USB Network
is open the PC has that address, and the [services by
radio](net-services.md#by-radio) are silent. This adds a choice, and a list
that says who answers where.

## The choice

USB Network > By radio > While PC is on, `net_air_usb`:

| Value | Own ID, USB Network open | Own ID, closed | Second ID |
|---|---|---|---|
| PC (default) | all to the PC | the radio | not used |
| Services | the ports of the radio's services to the radio, the rest to the PC | the radio | not used |
| Second ID | all to the PC | ping, and the radio's own connections | the services and ping, always |

USB Network > By radio > Second ID, `net_air_id`, 0 for none. One that is 0,
the own ID, or above 16776415 is none, and the choice then works as PC.

Both ways are offered: they share all but the question "is this packet for the
radio?". Services needs no second ID, which not everybody can get; Second ID
hides nothing from the PC.

Every other rule of By radio stays: Answer is the consent, the password, the
contacts, the longest answer and the share of time.

### Services: which packets

A packet to the own ID is the radio's if all of this holds:

- the services by radio run: Answer is on, in a mode that carries data, and
  there was enough memory;
- it is whole, no fragment, from the station that sent it, without IP options;
- TCP to a port that is on by radio: 80 with Services, 7, 9 and 13 with the
  test services, 23 and 87 with Command line and Group messages;
- or UDP to 7, 9, 13, 123 (test services) or 4008 ([status by
  radio](remote-status.md), which has its own consent), and its source port is
  1024 or higher.

Else it is the PC's. So:

- **Answers to connections of the PC** go to the PC: they come to a port above
  49151 (RFC 6335), Linux 32768. The source port rule keeps an NTP answer, from
  123 to 123, with the PC.
- **A web server on the PC** at port 80 cannot be reached by radio meanwhile;
  on another port, as 8080, it can.
- **Ping** and all other ICMP is the PC's. It answers, if USB net TX is on.
- **Fragments** are the PC's, also those to a port of the radio, as later ones
  have no port. The radio's services announce segments that fit.
- **A station that is no contact** gets silence, not the PC, on such a port.
- **The host link** by radio (4007) rests while USB Network is open: there is
  one session, and the cable has it.

### Second ID

- The radio reads all packets of the channel and compares the ID itself: no
  filter of the modem has to be changed.
- It is for IP packets only. Calls, texts and files still go to the own ID.
- Confirmed packets to it are acknowledged from it, with Data ack on.
- The own PC reaches the radio at the cable, by 10.184.255.1. A packet of the
  PC to the second ID is refused (host unreachable) and never transmitted: the
  radio cannot hear itself.
- The radio's own connections (browser, terminal, ping) keep the own ID.
- The ID must not be in use elsewhere. RadioID gives one person several IDs.

### Never two answers

The rtx thread asks once for each packet, `netAir_rx()`; its answer decides
whether the PC sees the packet. The radio takes it, or the PC does, never
both, also when the radio then drops it.

### Two networks at once

The services now run on the cable and by radio at the same time, each with its
own three connections. The chat room is one room for both. By radio 12 KB of
heap have to be free to start; with USB Network open 8 KB, as the mode has its
memory by then. With less the PC has everything, and the list says so.

## The list

USB Network > All addresses, Tools > All addresses, `rtxctl.py net`;
`core/net_overview.h`. The radio makes the rows, so all show the same:

| Heading | Row | Example |
|---|---|---|
| At the cable | Radio | 10.184.255.1 |
| | PC | 10.184.55.253 |
| On the air | Own ID | 12.35.55.253 |
| | 2nd ID | 12.35.56.3, only with that choice |
| | Answers | who can answer there: PC, Radio, Both, Nobody |
| | Ping | who answers one: the same words |
| PC by Addresses | 10. (10.184), 12.ID, Own | the PC with each choice of Addresses |
| Services of the radio | Web page 80, Command 23, Chat 87, Tests 7-123, Host link 4007, Status 4008 | Off, Cable, Air, Both, Waits |

"Air" means that it would answer now: in this mode, with this choice, with USB
Network as it is. "Waits": on in the settings, but neither the cable nor the
channel is there for it. PC counts only with USB net TX on.

Host link: `HOSTLINK_CMD_NET`, operation 5, row (1); then the name, a NUL and
the value, `-ENOENT` after the last row. Also over UDP; it sends nothing.

## Memory

Static RAM: 5 bytes in each copy of the settings, and one pointer. Heap, only
while both networks run: 2 456 bytes for the second set of connections and
1 592 for the packets by radio.

## Tests

`tests/unit/net_address_share.cpp`: a simulated cable and channel at once, all
three choices with USB Network open and closed, who answers TCP, UDP, ping,
fragments, NTP answers, closed ports; the consent and the contacts; a page at
both sides at once; the rows of the list. `net_talk.cpp`: one chat room for
both. `dmr_opmode.cpp`: the PC does not see what the radio took, and the
acknowledgement from the second ID. `M17_net.cpp`: the same combinations
through the M17 mode, frame by frame, plain, confirmed, repeated and bundled.

On an MD-UV390 Plus, 2026-12-31: the list of addresses, and 10.184.255.1 at the
cable. **Not tested there**: the choices of *While PC is on*, *Own* and *12.ID*;
anything of it on the air.
