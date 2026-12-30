<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# IP over DMR

IP packets between radios as DMR packet data (ETSI TS 102 361-1 and
102 361-3), SAP 4, up to 500 bytes. The air side is `dmr_data`; this file is
about what carries the packets to a computer.

## Stage 1: `rtxctl.py tun`

```
sudo scripts/rtxctl.py mode dmr
sudo scripts/rtxctl.py tun                # until Ctrl-C
ping 12.35.55.253                         # radio 2308093
```

A TUN interface (`dmr0`) on a Linux PC. No firmware is involved beyond the
host link commands SEND_DMR_DATA and STATUS and the DMR data event.

* Addresses: radio N is 12.N, its ID written as three octets, in the network
  12.0.0.0/8. The interface gets the address of the radio's own ID. While it
  is up, hosts of the real 12.0.0.0/8 cannot be reached from that PC.
* MTU 500. IPv6 is turned off on the interface.

### What is transmitted

Every packet sent goes on the air, so the script drops more than a router
would:

* only packets to one radio (ID 1 to 16776415) are sent, as individual calls;
* a talkgroup is sent to only when named: `--group 91` sends packets for
  12.0.0.91 as group calls;
* broadcast (12.255.255.255 is the all call), multicast, IPv6, other
  networks and the radio's own address are dropped;
* before each packet the channel must be quiet: the level under the squelch
  in two looks in a row, 0.2 s apart. After `--wait` seconds (10) the packet
  is dropped; `--wait 0` sends at once. Firmware whose STATUS has no squelch
  level is refused, unless with `--wait 0` or `--rx-only`;
* `--queue` packets (8) wait for the air, further ones are dropped;
* `--rx-only` never transmits.

Received packets reach the PC when sent to the radio's own ID or to a
talkgroup.

### Limits

A burst every 60 ms at rate 1/2 is about 200 bytes/s (computed, not
measured). Ping and UDP work with long timeouts; TCP crawls, since each
acknowledgement turns the radio round.

### Tests

`scripts/test_rtxctl.py`: the filter, the queue, the wait for the channel;
and `TunDriver`, pings of 84 and 500 bytes and a broadcast through the
kernel's TUN driver in a user namespace, with a simulated peer. On the air
between two radios: not tested.
