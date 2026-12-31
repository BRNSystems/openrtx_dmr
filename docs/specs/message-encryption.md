<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Encrypted text messages

Texts between own radios over M17 packets and DMR data (`CONFIG_MSG_CRYPT`).
Off by default, one switch turns all of it off at runtime. **Encryption is
forbidden on amateur bands in most countries**: the radio says so when it is
switched on. Voice is not touched. On an MD-UV390 Plus, M17 at 433.5 MHz,
2026-12-31: a text of the radio was opened on a PC with another library, one of the
PC by the radio; an older copy and a false sender were told apart. DMR was not tried.

## Behaviour

- Messages > Settings > Private text, setting `msg_encrypt`. Off: every text goes
  out in clear and nothing is decrypted, whatever the contacts say.
- `/keys/messages.csv` holds up to 8 keys, `name,` and 64 hexadecimal digits: a
  name of 8 letters, digits, `-` or `_`. The same line belongs into each radio.
- A contact of `/msg/contacts.csv` names its key in a fourth column, or in the
  row Key of the contact on the radio. M17 and all DMR formats.
- 32 characters at most, as the frame of 64 also holds nonce and tag.
- The compose screen shows the name of the key, or "In clear", beside Send.
- Received: every key is tried. Read, the message is marked "Encrypted",
  with `*` in the inbox. One that no key opens is kept as received and marked
  "Not readable"; an old one is marked "Old copy". The very frame taken last
  from a radio, once more, is not shown: see [Repetitions](#repetitions).

**Never in clear by mistake.** With the switch on, a text to a contact with a
key is encrypted or not sent: with the key missing, the text too long, the
state not written, another mode, or a line of the contacts file that could not
be read and might be this contact. This holds for the messenger, the host link
and the scripts, which all pass `msgCrypt_seal()`. The [gateway](gateway.md)
sends to no contact with a key, and passes on nothing that was encrypted. A
recipient without a key, or not in the contacts, gets the text in clear. An
M17 address with a character M17 has no code for, a blank as well, or of more
than nine characters is refused: it would reach another callsign than the one
looked up.

## Frame

`~E` and base64 without padding (RFC 4648) of

| Bytes | Content |
|---|---|
| 3 | number of the sending radio |
| 3 | counter |
| n | text, encrypted |
| 8 | tag |

Printable, so it passes every text format of M17 and DMR; other radios show it.
AES-256 (FIPS 197) in CCM (NIST SP 800-38C): q = 2, tag of 8 bytes, nonce of 13
bytes: number, counter, 7 zero bytes. The associated data is "OpenRTX text", M
or D for the mode, sender and recipient as text, 9 bytes each, padded with
zeros: a frame sent again under another name does not open.

## Nonce

It must never repeat with a key. The state is in `/keys/state.csv`:

- The number is random, 24 bits, drawn once by the hardware generator. It stands
  beside the unique ID of the chip: copied to another radio with the keys, the
  state is not taken there and a new number is drawn.
- The counter after this one is written, and the file closed, **before** a
  message goes out. After a restart it goes on from there; a loss of power in
  between skips one. Without a written file nothing is sent.
- Without the file, or with a damaged one, and when the counter is used up,
  there is a new number.

What is left: a backup of `state.csv` put back into the same radio repeats
nonces. Do not restore this file; delete it instead.

## Replay

The highest counter of each of the last 16 senders is kept in the same file.
Only a higher one is taken; it is written after the tag was checked. A 17th
sender pushes out the oldest. A receiver that lost the file takes old messages
once more.

### Repetitions

In the DMR format "DMR" the recipient acknowledges a text. If only that is lost,
the sender repeats the frame as it was: same nonce, same bytes. So:

| Counter, tag right | Shown | Acknowledged |
|---|---|---|
| higher than the highest | yes | yes |
| equal to the highest | no | yes |
| lower | "Old copy" | no |
| not to be told, or the state not written | "Old copy" | no |

This does not weaken the protection:

- An equal counter is looked at only after the tag was checked with the nonce,
  the text, the sender and the recipient. A radio uses a nonce once, so a right
  tag with the same number and counter is the same frame, not another one.
- Nothing changes with it: no text is shown and the highest counter stays. Who
  replays the last frame gets one more acknowledgement, and no text.
- The sender makes no new nonce for a repetition, as it encrypts nothing: it
  sends the stored frame. Text sent anew by the user has a new nonce.

The acknowledgement waits until the UI thread, which decrypts, has stored the
text (`state.smsTaken`), some tenths of a second. If it could not be stored,
there is none. The rtx thread remembers the last text (sender, number of the
message, CRC) and what became of it, and answers most repetitions by itself.

The acknowledgement itself is in clear, as the format has it: whoever can
transmit can forge one. "Confirmed" is no proof.

## Keys

`/keys` is closed to scripts, web page and host link over the network, as `/sys`
(`net_guard.c`); the cable reads it. Whoever holds the radio has the keys, and
the texts: the inbox keeps them readable. The mode, the addresses, the length
and the time are not hidden. There is no forward secrecy: change keys now and
then.

AES has no tables: the S-box is computed, so that time and memory access do not
depend on the key. It takes some ms a message.

## Code

`core/aes256.h`, `core/msg_crypt.h`, `peripherals/uid.h`. Tests with the vectors
of FIPS 197 C.3 and of NIST CAVP (CCM, VTT256): `tests/unit/aes256.cpp`,
`tests/unit/msg_crypt.cpp`.
