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

The page USB Network on the radio (main menu) shows the address of the PC and
the settings. All are off by default and apply at once.

| On the radio | Setting | Meaning |
|---|---|---|
| Services | `net_services` | Off, Page, or Page and test services |
| Page may change | `net_change` | forms are taken; needs the password |
| Password | `net_password` | 6 to 20 characters; empty: see below |
| Web pages > ... | `net_page_...` | one switch for each thing a page may show |

### What the pages show

| Switch | Page | Needs a password to be set |
|---|---|---|
| none, always there | `/radio/`, `/radio/status.json`: mode, frequencies, RSSI, clock, uptime | no |
| `net_page_details` | battery and heap, on the status page | no |
| `net_page_position` | GPS position, on the status page | yes |
| `net_page_messages` | `/radio/messages`: received and sent | yes |
| `net_page_calls` | `/radio/calls`: last heard | yes |
| `net_page_log` | `/radio/log`: event log | yes |
| `net_page_contacts` | `/radio/contacts`, `/radio/contacts.csv` | yes |
| `net_page_channels` | `/radio/channels` | no |
| `net_page_recordings` | `/radio/recordings/` | yes |
| `net_page_pictures` | `/radio/pictures/`: SSTV | yes |
| `net_page_scripts` | `/radio/scripts/`: list, state, texts, `log/` | yes |
| `net_page_www` | `/`: the folder `/www` | no |
| `net_page_run` | `/NAME.rtx`: page scripts of `/www` | yes |
| `net_page_board` | `/radio/board`: message board | no |
| `net_page_config` | `/radio/config`: radio and settings | yes |
| `net_page_files` | `/radio/files/`: the volume, read only | yes |

- What is switched off answers as what does not exist: the same 404. The
  status page links only to what is allowed.
- Without a password set, the pages of the last column with "yes" stay closed
  even when switched on. They answer 403 with the reason, and the menu shows
  "Locked".
- With a password set, everything but the bare status asks for it.
  `/radio/login` asks on purpose, for the full status page.

### Pages

- GET and HEAD. Lists come in pages of 20 rows, `?n=` is the first row.
- `/` is `/www/index.html` if the folder is allowed and has it, else the
  status page. Any other path outside `/radio/` is a file of `/www`, a
  directory its `index.html`. Known types: html, css, js, txt, json, png,
  bmp, wav; any other is a download.
- Files below `/radio/` are always downloads.
- `/radio/config`: frequencies, mode, bandwidth, squelch, channel, and those
  settings that `netGuard_settingWritable()` allows: the ones scripts may
  change, less those that make the radio write files. The TX power is on no
  form: more power is a matter of licence and of the antenna connected, for
  whoever stands at the radio.
- `/radio/board`: the last 32 notes, a name of 16 and a text of 100
  characters each, in `/msg/board.bin`, 4 KB. One note in 10 s at most, none
  while the radio transmits.

### Page scripts

`/www/NAME.rtx` is a script of [automation](automation.md) that writes the
page with ECHO. Examples: `scripts/examples/www/`.

- `$form.NAME` is the value NAME of the query or, for POST, of the form: at
  most 66 characters, escaped for HTML, "" if it was not sent. It is a value
  only, never a statement. In an attribute it needs quotes:
  `ECHO "<input name=a value='$form.a'>"`. A line of ECHO is cut after 66
  characters.
- `$form.token` is the token a form of the page has to send as `t`.
- Commands run only for a POST with that token and `net_change` on, and only
  those of the configuration page. **None transmits, whatever `script_tx`
  says.** LOG, NOTIFY, BEEP and LED do nothing.
- One at a time, 10 s of running or waiting, 16 KB of output, and 12 KB of
  heap free at the start; else the page says so (503). Events do not reach
  it: a script with ON runs into its time limit.
- An error in the script gives a page with its line (500), or, once the page
  has begun, a last line that names it.
- Scripts in `/scripts` are never run by a request.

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

### ICMP

On USB, from RFC 792, 1122 and 1812:

- Echo reply for 12.255.255.1. The PC itself answers for 12.N of the radio's
  own ID, as that is the PC's address while USB Network is on. So exactly one
  of the two answers for each address.
- Port unreachable for a closed UDP port, protocol unreachable, time exceeded
  where the radio forwards to the air, fragmentation needed, prohibited, host
  unreachable.
- Never in answer to an ICMP error, a broadcast, a multicast, a talkgroup or
  a later fragment; 10 errors a second at most.
- No timestamp reply: nothing here needs it, SNTP gives the time.

## Limits

- 3 TCP connections, one block of 460 bytes on its way in each, no window
  scaling, SACK, urgent data or fast retransmission. One HTTP request a
  connection, which the radio closes, within 10 s.
- A request target of 192 bytes, a header line of 460 (longer ones are
  skipped, but Authorization gives 431), a form of 400 bytes.
- No TLS: see below.

## Security

**Traffic is authenticated, not encrypted.** Whoever can listen on the cable
or on a network the PC forwards to reads what is transferred. Who recorded a
login can guess a weak password on a computer of his own, as fast as it
computes SHA-256; a random one of 12 characters or more is out of reach, a
word is not.

The password lies as text in `/config/settings.ini` and in `/sys`, as the PIN
does, so USB Files (MTP) and the serial port read it. It is a secret setting:
never in a script, in a log or, once typed, on the screen.

**Closed files.** Neither the web page nor the host link over UDP opens,
lists, writes or renames `/sys` and all below it, and every file whose name
starts with `/config/settings` (the settings, their temporary file and their
backup). A path has to be written in the one plain way: "//", "." and ".."
are refused, also percent encoded. **A copy of these files under another
name, made on the PC, is a file like any other.**

### Host link over UDP

**It changed on purpose**: until now it took every command from anyone who
could reach the address. Without a password set it now answers a ping only,
and `net_password` has to be set for `rtxctl.py -p udp`. With the password
it runs everything but the closed files, the raw NVM and what writes it. The
serial port never asks: whoever holds the cable holds the radio, and a
forgotten password is replaced there or on the radio.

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
  name at 12.255.255.1 gets nothing (421).
- Changes are POST only, with Origin and Referer, when sent, of the radio,
  and a random token made anew each time the server starts. No CORS header.
- Every value is escaped, whoever it came from. Own pages forbid scripts and
  frames (Content-Security-Policy). Page scripts may load files of `/www`,
  but no code inside the page runs, so a value written in a wrong place stays
  harmless. Static pages in `/www` belong to the user and share the address
  with the configuration: do not put a page there that you do not trust.
- Nothing over HTTP transmits, presses the PTT, enters the bootloader, writes
  the NVM or a file other than the board's. Forms and page scripts pass one
  gate, `netGuard_page()`, narrower than that of the scripts.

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

## Parts

| File | Task |
|---|---|
| `core/tcp.h` | TCP |
| `core/net_services.h` | table of services by port, the memory, the small services |
| `core/http.h` | texts, requests and Digest, without the radio |
| `core/http_server.h` | a connection, and who gets what |
| `core/http_pages.h` | the pages, row by row, and their switches |
| `core/net_board.h` | message board |
| `core/script_page.h` | page scripts |
| `core/net_guard.h`, `net_action.h` | the gate for paths, commands and settings |
| `core/net_auth.h`, `sha256.h` | session of the host link, limit of guesses |

## Threads and memory

The USB network thread runs TCP and the UDP services. The host link thread
runs the web pages, as it does the scripts: files, commands and their stack
are its business already. Nothing is allocated unless USB Network is shown and
`net_services` is on.

On `openrtx_mduv3x0p`, against the branch this one started from:

| Memory | Bytes | When |
|---|---|---|
| Flash | 27 088 | always (708 860 before, 735 900 + 48 of data now) |
| Static RAM | 104 | always |
| Heap, TCP | 1 548 | services on |
| Heap, HTTP | 824 | services on, 236 of them for each connection |
| Heap, chargen | 12 | services on |
| Heap, session of the host link | 100 | USB Network on |
| Heap, page script | about 2 000, for its compiler up to 4 300 more for a moment | while it runs |

Together 2 384 bytes for the services, besides the 11 KB of USB Network
itself. The RT-4D did not grow.

Stack, `scripts/stack_depth.py`: the host link thread at most 3 452 of 4 096
bytes, on a path (sending a recording) the gate refuses; the USB network
thread at most 1 132 of 2 048.

## Tests

Unit tests, also with the address sanitizer: `sha256.cpp`, `tcp.cpp`,
`net_auth.cpp`, `net_guard.cpp`, `net_services.cpp`, `http.cpp`,
`http_server.cpp`, `netcard.cpp`, `netbridge.cpp`; `scripts/test_rtxctl.py`
logs in to a radio of its own.

`scripts/net_services_check.py` runs the same code on a TAP device in a
network namespace of its own and tries it with ping, sockets, curl and
rtxctl.py, also with 10 % of the packets lost. No root and no radio.

**Not tested**: the radio itself, browsers, Windows and macOS.

## Isolation

`CONFIG_NET_SERVICES`, on the MD-UV3x0 family (with `CONFIG_USB_NET`) and
Linux for the tests; needs `CONFIG_FLASH_FS`, `CONFIG_SCRIPT` and
`CONFIG_HOSTLINK`.

## Later

- **Over the air.** Packets of other radios go to the PC and never reach the
  services, whatever the settings. Answering them transmits: that needs
  settings of its own, off by default, a limit of the time on the air, and
  timers for a slow half duplex link.
- **Clients on the radio**: a text browser, telnet, raw TCP and UDP, IRC, and
  more servers. TCP needs an active open (SYN-SENT) for it and a buffer that
  sends and receives at once; the connection table, the timers and the
  service table by port stay. Names need a small DNS client over UDP.
- A separate password for reading only.
