<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Network clients

The radio uses the network itself: a text browser, a terminal (telnet, raw
TCP and UDP) and IRC under Menu > Tools, and from the PC through
`rtxctl.py nc`. Two small servers belong to the same code: a command line and
a chat room. The servers for the PC are in [net-services.md](net-services.md).

## Ways out

`net_way`, chosen on each of the screens:

| Way | Reaches | Needs |
|---|---|---|
| Radio | other stations, by DMR ID or 10.184.x.y or 12.ID | DMR or M17, a DMR ID set |
| PC | the PC, and what it routes for the radio | the USB cable; the screen starts USB Network and ends it |

- The PC does not route by itself: the guide says what to set there.
- An address that belongs to the other way is refused with the reason. The
  radio never picks a way, as one of them transmits.
- By radio all of it is transmission of the user: it starts with his key, and
  goes through `dmrNet_takeTx()` with the TX locks, on the channel where he
  asked only. `net_air_time` and `net_air_share` hold as for the services;
  the screen says when they stop it. Leaving the screen ends the connection,
  with one last packet (RST) to tell the other side.
- What repeats by itself is counted: 4 times a segment, 4 times a question
  for a name. An open connection where nobody speaks sends nothing.

## Connection

`core/net_socket.c`: one at a time, 1.3 KB of heap while its screen is open,
and by radio the 1.6 KB of `net_air.c`. One buffer of 460 bytes for each
direction. The screens poll it; the thread of the network does the rest.

TCP is `core/tcp.c`, the same as the servers', with an active open (RFC 9293,
3.10.7.3) and two tables of times:

| | cable | radio |
|---|---|---|
| first repetition | 1 s (RFC 6298) | 8 s |
| limits, then measured | 1 to 8 s | 4 to 40 s |
| tries | 5 | 4 |
| ACK waits for data | 20 ms | 400 ms |

A segment by radio is on the air for 0.6 to 5 s, and the answer waits for a
quiet channel. The timers rest while the radio transmits.

## Names

`core/dns.c`: one question for an A record over UDP (RFC 1035, 4.1), with
recursion wanted. The answer must come from the server asked, to the port of
the question, with its number and its name; both are random. CNAME records
are passed over: a resolver sends the address with them. No cache but for the
last name. `net_dns` has the server: an address, or by radio a DMR ID. Empty,
the PC is asked; by radio names then do not work.

## Browser

`core/browser.c`, polled by the screen. HTTP/1.1 (RFC 9112), one connection
for each page, `Connection: close`.

- **Addresses** (`core/url.c`): `http://host[:port]/path`, without `http://`
  too, 159 characters. A link is resolved against the page (RFC 3986, 5.2).
  `https:` cannot be opened, and says so. `file:/PATH` shows a page of the
  volume, less what `net_guard.c` keeps secret.
- **Answer** (`core/http_client.c`): read as it comes, nothing is kept but
  what is used. Content-Length, chunked, or up to the end. Up to 3 redirects
  are followed, which each cost a round trip; a login repeated because the
  server calls it too old counts as one. Only text is shown. Given up are a
  head of more than 8 KB or 10 minutes, a page after 30 minutes or 256 KB, and
  5 minutes without anything.
- **Page** (`core/html_text.c`, HTML Living Standard, 13.2.5, much
  simplified): a 2 KB window of text with 24 links and form fields. When it
  is full the radio stops reading and drops the connection; "More" loads the
  page again and skips what was shown. script, style and comments are left
  out. UTF-8 becomes ASCII where a letter has one.
- **Forms**: GET and POST (urlencoded), with text fields, hidden ones and
  buttons.
- **Password**: Digest with SHA-256 (RFC 7616), as the radio's own pages ask
  for. The realm, the nonce and the path are signed; the password is typed
  for a host and forgotten with the screen. Basic would show it to everybody
  on the channel and is refused, as is MD5.
- **Bookmarks**: `/config/bookmarks.txt`, one per line, `ADDRESS NAME`, 16
  lines in the first KB. A key on the page adds it.
- Back loads the page before, up to 4.

Over DMR 160 bytes take 0.6 s in the best case, and the 2 KB of a window about
30 s. Pages for the radio should be small.

## Terminal

`core/net_term.c`, with `core/net_console.c`: 1.2 KB of the last lines, and a
line typed on the keypad. Telnet (RFC 854): every option is refused, at most 40
times in a connection, and commands are dropped. Raw TCP sends the line with CR LF as well. UDP sends each line as a
datagram. Control characters and escape sequences are dropped.

## IRC

`core/irc.c` (RFC 1459, 2812, and modern.ircdocs.horse): NICK, USER, one
channel, PRIVMSG, NOTICE, JOIN, PART, QUIT, topic and errors; PING gets its
PONG, one in 20 s. A nick in use gets a `_`. CTCP is not answered, but /me is shown.
`/config/irc.txt`: server[:port], nick and channel, a line each. No password,
as there is no TLS.

By radio a PONG is transmitted without a key: only while the IRC screen is
open, which says so, and within the limits.

## Command line

`core/net_shell.c`, on a connection of `core/net_talk.c`. `net_shell`, port 23,
telnet or raw TCP; one at a time. Off by default. It
needs `net_password`.

    OpenRTX challenge: 0123456789abcdef0123456789abcdef
    Password or answer:

- **Answer**: the first 32 hexadecimal digits of HMAC-SHA256(password,
  "OpenRTX shell " and the challenge). `rtxctl.py nc --shell` and the radio's
  own terminal give it.
- **Password as text** works only with `net_shell` at Password. Everybody
  between the two, and by radio everybody, can read it: by radio it is never
  taken.
- The challenge proves who logs in, not who writes later: who controls the
  line can take over the connection. The commands are those that the network
  may give anyway.
- Commands: `help`, `status`, `exit`, `get SETTING` (no secrets), and those
  of [automation](automation.md) that the web pages allow
  (`netGuard_page()`, `netGuard_settingWritable()`), with `net_change` on.
  None transmits. By radio there is only `status`, as nothing signs a line.
- Wrong passwords count and wait as those of the pages do (Guessing in
  net-services.md); the third on a connection ends it. A minute without a
  login ends it (5 by radio), after it 10 minutes of silence. A new password
  ends it too.

## Chat room

`net_chat`, port 87 (IANA: any private terminal link). Off by default, no
password: a line of one goes to all others, with the name typed first. The
radio's user takes part in the terminal, as "(radio)". By radio only with
Answer on (`net_air`), and then the radio transmits each line to each station
there. The cable and the air are one room, 3 at a time on each (`TCP_CONNS`),
together with the pages. Who does not read
loses lines. Names have letters, digits, `-`, `_` and `/`, so nobody can be
"(radio)". The last lines are kept in memory: who joins gets three of them. The
[chat of the web page](web-guests.md) is the same room, and is there also without
`net_chat`; the radio's user can then take part as well.

Both servers run without `net_services`. A connection takes 0.9 KB of heap,
and is refused with less than 8 KB free.

## From the PC

`rtxctl.py nc HOST PORT` opens the radio's connection over the host link, so
that the PC reaches a station by radio without USB Network. Host link command
0x5C (`core/hostlink_net.h`), first byte the operation: open, status, read,
write, close. It closes
after 60 s without a command. By radio and by the network it is refused
(`net_guard.c`): else a stranger could make the radio call. With `-p udp`
`nc` therefore uses a socket of the PC, without the host link; a DMR ID is then
12.a.b.c.

## Security

Every byte that comes is hostile: no length is believed, all texts are cut to
their place and shown as printable ASCII only. Nothing that comes can start a
connection, transmit (but for the PONG and the acknowledgements), write a file
or run a command.

## Tests

- `tests/unit/tcp.cpp`, `dns.cpp`: vectors, forged answers, nonsense.
- `tests/unit/net_socket.cpp`: the client against the firmware's own servers,
  over the cable and the by-radio code, with 0, 10 and 25 % of packets lost
  (`far_station.hpp`).
- `tests/unit/browser.cpp`, `net_console.cpp`, `net_term.cpp`,
  `irc.cpp`, `net_talk.cpp`.
- `scripts/net_clients_check.py`: against programs of the PC through a
  network interface (python's web server, dnsmasq, busybox telnetd, ncat,
  telnet).

On an MD-UV390 Plus at the cable, 2026-12-31: browser (page, link, long page, back,
form), terminal, IRC, chat room and command line against servers on a Linux PC.
**Not tested**: any of it by radio.
