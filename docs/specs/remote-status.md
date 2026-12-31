<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Remote status

One radio asks another, over DMR data or M17 packets, how it is: mode, uptime,
battery, position. One UDP request, one answer, on the way of the services
[by radio](net-services.md#by-radio). On an MD-UV390 Plus, M17 at 433.5 MHz: the
radio answered `Status` 3 times of 3 and nothing with the setting off. `All` and
the asking screen are untested there.

## Behaviour

Tools > Status by radio, needs a channel that carries IP and an own DMR ID.

| Row | Meaning |
|---|---|
| To | DMR ID or 12.a.b.c; `*` is the dot |
| Show | Status, or All, which needs the password |
| Start (TX) | asks once |
| Answer | setting `remote_status`: Off (default), Status, All |

- `Status` answers anyone with the mode and the time since power-on.
- `All` also gives battery voltage, percent, and position with a fix, to who
  proves to know the network password (`net_password`), which has to be the
  same in both radios. Without one set it is as Status.
- The setting works without `net_air` and `net_services`, and opens nothing but
  this port. **With it on the radio transmits by itself**, within the limits of
  the services by radio: `net_air_time`, `net_air_share`, `net_air_contacts`,
  a quiet channel, the frequency it was asked on, every TX inhibit. As there,
  it is silent while USB Network is on.

## Protocol

UDP port 4008 on both sides. Numbers are little endian; every datagram starts
with "RS" and a type. NA is the nonce of the asking radio, NB of the asked one,
8 random bytes each.

| Type | From | Then |
|---|---|---|
| 1 ask | A | NA |
| 2 status | B | NA, NB, status |
| 3 prove | A | NA, NB, HMAC(K, "ask") (16) |
| 4 all | B | NA, result (1); if 0 status, details, HMAC(K, all before) (16); else seconds to wait (1) |

- Status: flags (1; bit 0: more with the password), mode (1), uptime in
  seconds (4). Details: battery mV (2), percent (1), 1 with a position (1),
  latitude and longitude in millionths of a degree (4, 4), altitude in m (2).
- K = HMAC-SHA-256(password, "OpenRTX remote status" ID of B (4) NA NB). The ID
  keeps an answer of one radio from passing as that of another.
- Result: 0 accepted, 1 refused, 2 too many wrong passwords, wait. The wait is
  that of `netAuth_wait()`.
- NB is used up by a right proof and lasts 60 s. A proof with another NB gets a
  type 2 with a new one; a recorded request gives nothing.

## What it does not protect from

The answer is in clear: **whoever listens gets the position too.** Who records
a proof can try passwords at home. The mode and the uptime are not proven. See
net-services.md, By radio.

## Code

`core/remote_status.h`; `core/net_air.c` hands over the requests,
`core/dmr_net.c` sends ours; the screen is in `ui_nettools.c`.
`tests/unit/remote_status.cpp`.
