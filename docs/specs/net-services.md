<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Network services

What the radio itself answers on [USB Network](ip-over-dmr.md), at its
address 12.255.255.1: a web page, small test services and, since they share
the password, the host link over UDP. TCP and HTTP are our own, written from
the RFCs; nothing is imported.

## Behaviour

The page USB Network on the radio (main menu) lists the settings below its
address. All are off by default and apply at once.

| Setting | Meaning |
|---|---|
| `net_services` | Off, Page, or Page and test services |
| `net_change` | the page may change things (needs the password) |
| `net_position` | the open status page shows the GPS position |
| `net_password` | 6 to 20 characters; empty: the network reads the status only |

### Who may do what

| | no password set | password set, not given | with the password |
|---|---|---|---|
| `/radio/`, `/radio/status.json` | yes | yes | yes |
| files in `/www`, except scripts | yes | yes | yes |
| `/radio/files/`, `/radio/messages`, reading `/radio/board` | no | no | yes |
| page scripts, `/www/NAME.rtx` | no | no | yes |
| `/radio/config`, writing on the board | no | no | with `net_change` |
| test services | yes | yes | yes |
| host link over UDP | ping | ping | everything but the secret files and NVM |
| host link on the serial port | everything | everything | not asked for |

What is refused for want of a password says so. **This changes the host link
over UDP on purpose**: until now it took every command from anyone who could
reach the address. The serial port never asks: whoever holds the cable holds
the radio, and a forgotten password is replaced there or on the radio.

### Pages

- `/` is `/www/index.html` of the volume if it is there, else the page of the
  radio. Any other path outside `/radio/` is a file of `/www`; a directory
  gives its `index.html`. GET and HEAD.
- `/radio/`: mode, frequencies, RSSI, battery, clock, heap, uptime.
  `/radio/status.json` is the same for programs.
- `/radio/messages`: the inbox, newest first, 50 at most.
- `/radio/files/`: the volume, directories as lists, files as downloads.
- `/radio/config`: frequencies, mode, bandwidth, squelch, channel and one
  setting at a time, those of `httpGuard_settingWritable()`. The TX power is
  shown on no form: more power is a matter of licence and of the antenna
  connected, for whoever stands at the radio.
- `/radio/board`: the last 32 notes, a name of 16 and a text of 100
  characters each.
- `/www/NAME.rtx`: a script of [automation](automation.md) that writes the
  page with ECHO. `$form.NAME` is the value NAME of the query or the form.

### Test services

| Port | Service |
|---|---|
| 7 UDP, TCP | echo (RFC 862) |
| 9 UDP, TCP | discard (RFC 863) |
| 13 UDP, TCP | daytime (RFC 867), UTC |
| 19 TCP | chargen (RFC 864), to measure the speed |
| 123 UDP | SNTP server (RFC 4330), from the radio's clock |

UDP answers go only to the PC's own address, sent to 12.255.255.1 and not to
a broadcast, and never to the ports of such services (7, 13, 17, 19), so that
two of them cannot talk to each other for ever.

## Limits

- 3 TCP connections, one block of 460 bytes on its way in each, no window
  scaling, SACK, urgent data or fast retransmission. One HTTP request a
  connection, which the radio closes.
- A request line of 192 bytes, a header line of 460 (longer ones are skipped),
  a form of 400 bytes.
- No TLS: see below.

## Security

**Traffic is authenticated, not encrypted.** Whoever can listen on the cable
or on a network the PC forwards to reads what is transferred. Who recorded a
login can guess a weak password on a computer of his own, as fast as it
computes SHA-256; a random one of 12 characters or more is out of reach, a
word is not.

The password lies as text in `/config/settings.ini` and `/sys/settings.bin`,
as the PIN does, so USB Files and the serial port read it. It is a secret
setting: never in a script, in a log or on the screen, and neither the web
page nor the host link over UDP opens, writes or renames these files, nor
reads or writes the raw flash that holds them.

### Host link over UDP

HMAC-SHA-256 (FIPS 180-4, RFC 2104) with the password as key. Numbers are
little endian; every datagram that is not SLIP starts with "RL" and a type.

| Type | From | Then |
|---|---|---|
| 1 hello | PC | PC nonce (16) |
| 2 challenge | radio | 1 if a password is set, PC nonce, radio nonce (16) |
| 3 login | PC | PC nonce, radio nonce, HMAC(S, "login") (16) |
| 4 welcome | radio | 0 accepted, 1 refused, 2 wait; PC nonce; if accepted HMAC(S, "welcome") (16), else seconds to wait (1) |
| 5 data | both | counter (4), MAC (12), SLIP frames |
| 6 no session | radio | nothing: log in again |

S = HMAC(password, "OpenRTX host link" PC nonce, radio nonce). The MAC of
data is HMAC(S, direction, counter, SLIP frames), direction 0 from the PC and
1 from the radio, cut to 12 bytes. A counter must be higher than the last one
taken. All is checked, in constant time, before a frame is looked at.

One session: the last login wins, and the older one ends. It ends too after 5
minutes without a valid datagram, with a changed password, and with USB
Network. The radio's nonce is used once and lasts 30 s.

A bare SLIP frame, as programs sent it until now, is answered to a ping only;
anything else gets EACCES.

### Web page

Digest authentication with SHA-256 and qop=auth (RFC 7616), so the browser
asks and never sends the password; any user name does. A nonce lasts 10
minutes, and each count `nc` of it is taken once.

- The Host header must be the radio's address, so a site that points its own
  name at 12.255.255.1 gets nothing.
- Changes are POST only, with Origin and Referer, when sent, of the radio, and
  a random token that is made anew each time the card starts. No CORS header.
- Own pages forbid scripts and frames (Content-Security-Policy); every value
  is escaped, whoever it came from. Files of the volume are always
  downloads. Pages in `/www` belong to the user and share the address with
  the configuration: do not put a page there that you do not trust.
- Nothing over HTTP transmits, presses the PTT, enters the bootloader, writes
  the NVM or a file other than the board's. Forms and page scripts pass one
  gate, `httpGuard_*`, narrower than that of the scripts, and page scripts
  cannot transmit whatever `script_tx` says.

### Guessing

After 3 wrong passwords in a row each further one makes the next wait twice as
long, from 1 up to 60 s, for the host link and the web page apart. An open
session is not touched, but during the wait nobody can log in.

## TCP

RFC 9293 with the host requirements of RFC 1122, passive open only.

- Checksum, offsets and lengths are checked before anything else; a segment
  out of order is dropped and the last acknowledgement repeated.
- Initial sequence numbers and nonces come from the random number generator
  (`peripherals/rng.h`).
- A block of more than half the buffer goes out as two segments: a receiver
  acknowledges every second one at once (RFC 1122, 4.2.3.2) and would keep a
  single one waiting for 40 to 200 ms.
- Retransmission after 1 s, doubled up to 8 s, given up after 6 tries. 30 s
  without a word from the PC end a connection.
- TIME-WAIT lasts 2 s and gives its place to a new connection: with 3 places
  the 4 minutes of the RFC would stop the server. A connection that has sent
  nothing for a second, as browsers open in advance, gives way too. With none
  free a SYN is dropped, and the PC tries again.

## Threads and memory

The USB network thread runs TCP and the UDP services. The host link thread
runs the web pages, as it does the scripts: files, commands and their stack
are its business already. Nothing is allocated unless USB Network is shown and
`net_services` is on; the session of the host link is part of USB Network.

NUMBERS

## Tests

`tests/unit/sha256.cpp`, `tcp.cpp`, `net_auth.cpp`, `net_services.cpp`,
`http.cpp`, `http_server.cpp`, `script_guard.cpp`; `scripts/test_rtxctl.py`
logs in to a radio of its own.

## Isolation

`CONFIG_NET_SERVICES`, on the MD-UV3x0 family (with `CONFIG_USB_NET`) and
Linux for the tests; needs `CONFIG_FLASH_FS`, `CONFIG_SCRIPT` and
`CONFIG_HOSTLINK`.

## Open

- Requests over the air: packets of other radios go to the PC and never reach
  the services, whatever the settings. Answering them would transmit; that
  needs a setting of its own, off by default, and a look at the airtime.
