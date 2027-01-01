<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Network services

What the radio itself answers on [USB Network](ip-over-dmr.md), at its
address 10.184.255.1, and if allowed [by radio](#by-radio): a web page, small
test services and, since they share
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
| Read password | `net_read_password` | a second one that only reads; empty: none |
| Web pages > ... | `net_page_...` | one switch for each thing a page may show |
| Writing | `net_write` | who may write in the chat and on the board: [web-guests.md](web-guests.md) |

### What the pages show

| Switch | Page | Needs a password to be set |
|---|---|---|
| none, always there | `/radio/`, `/radio/status.json`: mode, frequencies, RSSI, clock, uptime | no |
| `net_page_details` | battery, heap and whether the GPS has a position, on the status page | no |
| `net_page_position` | GPS position, on the status page | yes |
| `net_page_messages` | `/radio/messages`: received and sent | yes |
| `net_page_calls` | `/radio/calls`: last heard | yes |
| `net_page_log` | `/radio/log`: event log | yes |
| `net_page_contacts` | `/radio/contacts`, `/radio/contacts.csv` | yes |
| `net_page_channels` | `/radio/channels` | no |
| `net_page_recordings` | `/radio/recordings/` | yes |
| `net_page_pictures` | `/radio/pictures/`: SSTV, newest first, shown at the cable, listed by radio | yes |
| `net_page_scripts` | `/radio/scripts/`: list, state, texts, `log/` | yes |
| `net_page_www` | `/`: the folder `/www`; `/radio/own`: a list of it | no |
| `net_page_run` | `/NAME.rtx`: page scripts of `/www` | yes |
| `net_page_board` | `/radio/board`: message board | no |
| `net_page_config` | `/radio/config`: radio and settings | yes |
| `net_page_files` | `/radio/files/`: the volume, read only | yes |
| `net_page_aprs` | `/radio/aprs`: stations, distance and direction if the position may be shown | yes |
| `net_page_pocsag` | `/radio/pager`: the last 10 pages received | yes |
| `net_page_sensors` | `/radio/sensors`: heard in the mode OOK, while it is on | yes |
| `net_page_sonde` | `/radio/balloons`: heard in the mode SONDE, while it is on | no |
| `net_page_warnings` | `/radio/warnings`: up to 10 among the last 200 messages | no |
| `net_page_signal` | `/radio/signal`: the last 4 minutes, and the band scope while the radio is in it | no |
| `net_page_satellites` | `/radio/satellites`: next pass of each within 24 h | yes: it gives the place away |
| `net_page_chat` | `/radio/chat`, `/radio/chat.txt`: [chat room](web-guests.md) | no |
| `net_page_games` | `/radio/games` | no |
| `net_page_about` | `/radio/about`: model, version, callsign, bands, number of visits | no |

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
- `/radio/board` and `/radio/chat`: see [web-guests.md](web-guests.md).
- `?l=1` asks for the password also where guests are let in.
- **Scripts**: a page has none or one of three (`core/http_script.h`), without
  which everything works but the noughts and crosses. The status and the pages of
  what was heard load their rows again every 5 s while they are seen: `?f=1`
  gives the rows alone. By radio the pages have neither scripts nor a style.
- The satellites are looked for between the requests, 4 ms at a time; the page
  shows what was found so far.

### Editor

`/radio/edit?p=PATH`, setting `net_edit`, off by default (USB Network > Edit
files). The web page wrote no files before; the host link over UDP does for who
has the password, and the editor is open to nobody else. All of this is needed:
`net_edit`, `net_page_files`, `net_change`, the password (not the one for
reading), the token, and the cable: by radio there is no editor. Otherwise it
answers as what does not exist, or as any other form.

- Text files up to 8000 bytes: no control characters but tab and new line. CR
  is left out. Others are refused, so no binary file is broken. A path without a
  file makes a new one; its directory has to be there.
- The closed files of `netGuard_pathOk()` stay closed.
- The form carries size and CRC of the file as shown. If the radio or someone
  else changed it meanwhile, the answer is 409 and the file stays.
- It is written to `/config/edit.tmp` and renamed, so a failure leaves the old
  one. Not while the radio transmits (503).
- The form is the one that does not fit in a segment: up to 16000 bytes as
  sent, on the heap from its first byte to the answer, one at a time, and only
  for who may save. Of others it is read and thrown away: a browser whose nonce
  is old hears 401 after it and sends it again.

Who may edit files may also edit scripts and profiles. That they transmit is a
matter of their own settings, which are on no page.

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

UDP answers go only to the PC's own address, sent to 10.184.255.1 and not to
a broadcast, and never to the ports of such services (7, 13, 17, 19), so that
two of them cannot talk to each other for ever.

### ICMP

On USB, from RFC 792, 1122 and 1812:

- Echo reply for 10.184.255.1. The PC itself answers for 12.N of the radio's
  own ID, as that is the PC's address while USB Network is on. So exactly one
  of the two answers for each address.
- Port unreachable for a closed UDP port, protocol unreachable, time exceeded
  where the radio forwards to the air, fragmentation needed, prohibited, host
  unreachable.
- Never in answer to an ICMP error, a broadcast, a multicast, a talkgroup or
  a later fragment; 10 errors a second at most.
- No timestamp reply: nothing here needs it, SNTP gives the time.

## Addresses

On the air radio N is 12.N, always: DMR radios expect it, the short headers of
DMR need it, and a DMR ID says whom to call. At the USB cable the PC can have
others, as 12.x are real addresses on the Internet (`core/net_address.h`):

| Addresses, `net_address` | PC | Other stations | Radio itself | Network |
|---|---|---|---|---|
| 10.184 (default) | 10.184.x.y, the lower 16 bits of the ID | the same | 10.184.255.1 | 10.184.0.0/16 |
| 12.ID | 12.ID | 12.ID | 12.255.255.1 | 12.0.0.0/8 |
| Own | `net_ip`, as 44.1.2.3/24 | only those of `/config/hosts.txt` | the last address of the network, or the one before | by the prefix, 8 to 29; 24 without one |

`net_ip` takes any address of a computer; one that is not valid is as 10.184.
`/config/hosts.txt` has up to 32 lines `44.1.2.4 2308094 # who`, in the first
1024 bytes, and also works with 10.184. Both are read when USB Network
starts, and the PC gets its address by DHCP as before; one set by hand has to
be the same.

16 bits do not hold an ID. An address 10.184.x.y stands for the ID in the
list, else for one heard lately (8 are kept), else for the one that starts as
the own one does, so for most stations of the same country. A station whose
ID ends as the own one keeps its 12.x address, which the PC has no route to:
it needs a line in the list.

The radio changes the addresses, the checksums and the packet inside an ICMP
error. The other station sees 12.x and may have another setting.

**44.x** is public address space, given to licensed amateurs one by one, also
on ISM bands: the radio takes any address and asks for nothing.

## By radio

The same services for other stations, over DMR and M17 data, at 12.N of the
radio's own ID. **All off by default. `net_air` is the consent that the radio
transmits by itself**, also with nobody near it.

| By radio > ... | Setting | Meaning |
|---|---|---|
| Answer | `net_air` | the services of `net_services` answer by radio too |
| Changes | `net_air_change` | forms are taken by radio; needs `net_change` too |
| Host link | `net_air_hostlink` | UDP port 4007; needs the password |
| Refusals | `net_air_errors` | also say that a port is closed |
| Contacts only | `net_air_contacts` | answer only private contacts |
| Longest answer | `net_air_time` | 5 s to 3 min, default 10 s |
| Share of time | `net_air_share` | 1 to 50 % of five minutes, default 10 % |
| While PC is on | `net_air_usb` | who answers while USB Network is on, [spec](net-addresses.md) |
| Second ID | `net_air_id` | another ID for the services, 0 for none |

It needs no screen. It starts and ends with the settings and the mode: a DMR
or M17 channel, a DMR ID, no receive-only channel, TX not disabled. While USB
Network is on, the ID belongs to the PC and the radio is silent, unless [another
choice](net-addresses.md) is made. Another channel or mode ends all
connections.

**What is answered.** Packets to the own ID, from a single radio whose ID is
the one in the source address, whole and with right checksums. Never a
talkgroup, the all call, a broadcast or a fragment. The radio never opens a
connection. The switches of the pages and the password count as on USB.
chargen is not there by radio, and neither is a retransmitted SYN answered
twice.

**How it is sent.** By `dmrNet_takeTx()`, the way of the ping tool, with all
its gates: a quiet channel in two looks, the frequency on which it was asked,
RX only, TX disabled, the PIN lock, standby (`reply` is set, so "Answers"
lets it through). A transmission that is over the longest answer is cut. When
the share of time is used up nothing more is sent, also no answer to a ping
(`dmr_ping_reply`), until the five minutes have moved on.

**Timers.** Retransmission after 10 s at first, then by RFC 6298 between 4
and 60 s, 5 minutes of silence end a connection, 2 minutes for a request. One
segment is on its way at a time. The time in which the radio itself sends or
waits for the channel does not count.

**Load time.** At 200 bytes a second and with the turns of both stations a
page takes about 8 s and 1 s more for each 120 bytes. Pages are kept short: 8
rows and a link to more, no style.

| Request, simulated channel, Linux at the other end | Bytes | 5 % lost |
|---|---|---|
| `ping` | 84 | 2.2 s |
| `/radio/status.json` | 324 | 9 s |
| `/radio/` | 1 018 | 19 s |
| the same with a login, two requests | 1 018 | 27 s |
| `/radio/channels` with a login | 744 | 40 s, with a segment lost |
| `rtxctl.py -p udp:12.x.y.z status` | | 7 s |

On a clean channel the status page takes 14 s, 6 s of them sent by the radio:
with 10 % of the time it gives 5 pages in five minutes.

**Host link.** `netGuard_air()`: reading only (status, memory, log, trace,
codeplug, files but the closed ones), and with both settings for changes what
the web page may change. Never a command that transmits or presses a key, a
script, a file or flash written, the bootloader. No events and no KISS:
nothing is sent that was not asked for. Without the password it is silent.
One command at a time; an answer that is lost is asked for again.

**What it does not protect from.** Everybody hears the transmissions. A
recorded login lets anyone guess the password at home, at any speed: take a
random one of 12 characters or more. What the radio answers is not encrypted.
A DMR ID is easily forged, so "Contacts only" saves time on the air and is no
protection, and somebody with another's ID can make the radio use up its
share of time.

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

**The password for reading** (`net_read_password`) opens what the password
opens, and changes nothing. It counts only while the password is set: alone it
would open pages that stay closed on purpose.

| Service | With the password for reading |
|---|---|
| Web page | every page that is switched on; a form gets 401, so the browser asks for the other password. The board and the chat count its holder as a guest |
| Host link over UDP and by radio | the commands of the host link by radio without *Changes* (`netGuard_air()`); any other gets EACCES |
| Command line | `status`, `get`, `help`, `exit` |
| Status by radio | nothing: it is between radios with the same password |

If both are the same it is the full one. A login with either ends the session
of the host link before it, also that of the owner, and drops what that one
left waiting, so that no command runs with the rights of another login. The
wrong ones of both are counted together. The rights are not in the protocol:
the radio decides with every command.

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
  name at 10.184.255.1 gets nothing (421).
- Changes are POST only, with Origin and Referer, when sent, of the radio,
  and a random token made anew each time the server starts. No CORS header.
- Every value is escaped, whoever it came from. The Content-Security-Policy
  of the radio's pages forbids frames and every script but the one of the page,
  which it names by its SHA-256. Page scripts may load files of `/www`,
  but no code inside the page runs, so a value written in a wrong place stays
  harmless. Static pages in `/www` belong to the user and share the address
  with the configuration: do not put a page there that you do not trust.
- Nothing over HTTP transmits, presses the PTT, enters the bootloader, writes
  the NVM or a file other than the board's, and those of the editor if it is
  switched on. Forms and page scripts pass one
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
| `core/http_rows.h` | the rows of `http_guests.c`, `http_edit.c`, `http_heard.c`, `http_signal.c`, `http_satellites.c`, `http_about.c` |
| `core/http_script.h` | the scripts in the pages |
| `core/net_board.h`, `net_room.h` | message board; what the chat room remembers |
| `core/net_bucket.h` | limit for guests |
| `core/script_page.h` | page scripts |
| `core/net_guard.h`, `net_action.h` | the gate for paths, commands and settings |
| `core/net_air.h` | the services by radio: packets, limits, start and end |
| `core/net_hostlink.h` | the host link over UDP, for the cable or the radio |
| `core/net_address.h` | addresses at the cable |
| `core/net_overview.h` | the list of all addresses |
| `core/net_auth.h`, `sha256.h` | session of the host link, limit of guesses |

## Threads and memory

The USB network thread runs TCP and the UDP services. The host link thread
runs the web pages, as it does the scripts: files, commands and their stack
are its business already. By radio it runs TCP too, and the rtx thread only
puts a packet into memory or takes one out. Nothing is allocated unless
`net_services` is on and USB Network is shown, or `net_air` is on in a mode
that carries data. If there is too little memory, less than 12 KB free by
radio (8 KB while USB Network is on), the services stay off and the mode works on.

On `openrtx_mduv3x0p`, against the branch this one started from (710 824
bytes of flash, 3 344 of data):

| Memory | Bytes | When |
|---|---|---|
| Flash | 27 080 for the cable, 8 888 more by radio, for the addresses and their menus | always |
| Static RAM | 104, and 160 more | always |
| Heap, TCP | 1 612 | services on |
| Heap, HTTP | 832 | services on |
| Heap, chargen | 12 | services on at the cable |
| Heap, by radio | 1 592 | `net_air` on in a data mode |
| Heap, host link | 3 372 | USB Network on, or by radio with its setting |
| Heap, list of stations | 256 | with `/config/hosts.txt`, while USB Network is on and after |
| Heap, page script | about 2 000, for its compiler up to 4 300 more for a moment | while it runs |

So the services by radio take 4 036 bytes, with the host link 7 408; at the
cable 2 456 besides the 11 KB of USB Network itself. The RT-4D did not grow.

Stack, `scripts/stack_depth.py`: the host link thread at most 3 564 of 4 096
bytes, on a path (sending a recording) the gate refuses; the USB network
thread at most 1 132 of 2 048. By radio the host link thread needs no more than
that, and the rtx thread 292 bytes to take a packet.

## Tests

Unit tests, also with the address sanitizer: `sha256.cpp`, `tcp.cpp`,
`net_auth.cpp`, `net_guard.cpp`, `net_services.cpp`, `http.cpp`,
`http_server.cpp`, `netcard.cpp`, `netbridge.cpp`; `scripts/test_rtxctl.py`
logs in to a radio of its own.

`scripts/net_services_check.py` runs the same code on a TAP device in a
network namespace of its own and tries it with ping, sockets, curl and
rtxctl.py, also with 10 % of the packets lost. `--air` puts a channel of 200
bytes a second between them that loses 5 %, `--private` and `--own` use the
other addresses. No root and no radio.

By radio: `net_air.cpp` with a simulated half duplex channel, up to 25 % loss,
and every gate; `net_address.cpp`; `dmr_opmode.cpp` checks that the DMR mode
keys the transmitter for an answer, also in standby, and not with TX off.

On an MD-UV390 Plus with a Linux PC at the cable, 2026-12-31: status page, login and
a wrong password, channels, files, message board, time, echo, SNTP, `rtxctl.py -p
udp`, refusal of `/sys` and `settings.ini`. By radio, M17: a pager got the answer
401 (login needed), and *Status* of [remote-status.md](remote-status.md).

The pages of [web-guests.md](web-guests.md) and those of what was heard ran only on a
PC: 12 visitors and one on port 87 at once, and Chromium with its scripts.

**Not tested**: a whole page by radio (it does not arrive at the pager yet), DMR, the
host link by radio, pages by scripts, Windows and macOS.

## Isolation

`CONFIG_NET_SERVICES`, on the MD-UV3x0 family (with `CONFIG_USB_NET`) and
Linux for the tests; needs `CONFIG_FLASH_FS`, `CONFIG_SCRIPT` and
`CONFIG_HOSTLINK`.

## Later

- **Routing by radio.** On the air a packet has the addresses 12.ID, so only
  stations of the list can be reached with own addresses, not a network
  behind one of them.
