<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# What became of a message sent

Texts written on the radio in the DMR format "DMR" (Motorola TMS) and in APRS
ask the recipient for an acknowledgement. The inbox shows whether it came.
The other formats and modes have none: they stay "sent".

## Behaviour

| Inbox | Reading it | Means |
|---|---|---|
| `>` | | sent, nothing more is known |
| `+` | Confirmed | the recipient acknowledged it |
| `!` | No answer | none came in time, or APRS answered `rej` |

- A late acknowledgement turns "No answer" into "Confirmed", until the next
  message is sent.
- Only the message sent last is followed, and not across a power-off.
- Setting `msg_repeat` (Messages > Settings > Repeat, default Off): 2, 3 or 5
  repeats, 10, 20, 40, 80, 120 s after the one before. "No answer" comes 30 s
  after the last one at the earliest. With Off the message is sent once, and is
  still marked when its acknowledgement is heard.
- A repeat waits for a quiet channel and for TX to be allowed, two minutes at
  most, then the message is given up. It is sent from any screen of the same
  mode, not in standby, nor on a receive-only channel.
- DMR: the message asks for a TMS acknowledgement; repeats carry the same
  sequence number, which receivers use to drop them, with the text: a sender
  that was restarted counts from 0 again. The acknowledgement has to come from
  the recipient with that number. [Encrypted
  texts](message-encryption.md#repetitions) get it only when they are no old
  copies.
- APRS: the message gets a number, `{001` to `{999`; the first after power-on
  comes from the clock. `ackNNN` or `rejNNN` to the own callsign and SSID, from
  the addressee, answers it; these are never shown as messages. With Off the
  radio goes back to the mode it was in at once, so the answer is heard only
  when the channel is in APRS mode itself; with repeats it stays in APRS until
  the answer or the end.
- Messages of the host link are sent as before: neither followed nor repeated.

## Interfaces

- `core/msg_delivery.h`: when to repeat and give up. No hardware, unit tested.
- `state.smsTag`: set by the messenger with the request, reset once it is
  taken; `rtxStatus_t.smsTxTag`. The result: `smsDeliveryTag`, `smsDelivery`.
- `sms_history_set_delivery()`: a byte per record after the 36 records of a
  sector, in space that was free. Records keep their format; older inboxes
  read as "sent".
- `ui/default/ui_msg_delivery.c`: from the tag to the stored message.

Sources: APRS Protocol Reference 1.0.1 chapter 14
(https://hamwaves.com/prs/doc/2000.aprs.1.01.pdf); TMS as in
`protocols/data/dmr_sms.c`.

## Tests

`tests/unit/msg_delivery.cpp`, `sms_history.cpp`, `dmr_opmode.cpp`. On the air:
open.
