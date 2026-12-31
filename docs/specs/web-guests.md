<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Chat room, board and guests of the web page

What visitors of the radio's page can write, with a browser and nothing else.
The server, its password and its switches are those of
[net-services.md](net-services.md), the room is that of
[net-clients.md](net-clients.md).

## Who may write

| Setting | Values | As delivered |
|---|---|---|
| `net_write` | at the cable: nobody, with the password, everyone | with the password |
| `net_air_write` | the same by radio | nobody |

It is for the chat and the board only. With **everyone**, these two pages are open
without the password, to read and to write, also when one is set. All other
pages keep their rules. `net_change` is for the frequency and the settings and
has nothing to do with it.

A guest is who writes without the password.

## Chat room

One room for the page, for port 87 and for the radio's user in Tools > Terminal
> Own chat. It is there while `net_chat` (port 87) or `net_page_chat` (the page)
is on and a network is. Any number of people take part from the page: the radio
keeps nothing for each of them.

- `/radio/chat?a=NAME`: the page. NAME has up to 16 letters, digits, `-`, `_`,
  `/`. Without one it is reading only.
- `/radio/chat.txt?a=NAME&n=N`: the lines after number N, for programs, for the
  script of the page and for slow links:

      17 3 anna bob (radio)
      <anna> hello
      * bob joined

  First the number of the newest line, how many people are there, and their names
  (as many as fit in 160 bytes). Then the lines, oldest first; by radio the last 8
  at most. A number higher than the newest one (the radio was switched off in
  between) gives all lines.
- Writing is a POST of `t` (the token in the form of the page) and `x` (the text) to
  either address. The answer leads back to it, so a program gets the new lines at
  once.

The page asks every 3 s, every 15 s while it is not seen, with a script of its own.
Without scripts, and by radio, it is a form and the link "Again".

**Kept**: 1536 bytes of the last lines, on the heap while the room is there; never
on the flash. A line has a number, and the oldest lines go.

**Who is there**: a name counts for 3 minutes after it asked last. 16 names from the page
are listed. More are only counted, by a hash in a table of 256 bits: some
too few when they are many. A name is no proof of who somebody is: two visitors may use the same
one. But nobody gets the name of who is there by port 87, nor `(radio)`.

By radio each line goes to those connected to port 87 there, as before: the radio
transmits what others write only with `net_air` on. For visitors of the page
nothing is sent unless they ask.

## Board

`/radio/board`: 64 notes, a name of 16 and a text of 100 bytes, newest first, 20 on
a page (8 by radio), in `/msg/board.bin` (8 KB). The oldest go.

- A note is never changed. With the password each has a button that deletes it.
- A note written with the password is marked "owner".
- **Wear of the flash**: notes wait in memory, 4 at most, and are written together a minute
  after the first, or when there are 4, at the end of the network and when the
  radio is switched off. Without power they are lost. Nothing is written while
  the radio transmits.
- A file of the former board with 32 notes is read on.

## Limits for writers

| | Guests, all together | With the password |
|---|---|---|
| Chat | 8 lines, then one in 2 s | none |
| Board | 4 notes, then one in 30 s | 4 notes, then one in 10 s |
| Text | 160 bytes in the chat, 100 on the board | the same |

They count for all guests together: an address or a name proves nothing. So a guest can
use up the share of the others, but neither the memory nor the flash.

A form has 400 bytes, encoded. Browsers without the script send an accented letter as
6 bytes, so about 55 of them fit.

## Security

- All that is written is shown as text: in HTML `& < > " '` are escaped, in
  `chat.txt` the type is text/plain with `nosniff`, and scripts of the page only ever set
  text. No page takes code from what is written: the
  Content-Security-Policy names the one script of the page by its hash.
- Taken out before it is kept: control characters (also those of terminals, C1
  too), broken UTF-8, and characters that are not seen or turn the direction of a text
  (U+200B to U+200F, U+2028 to U+202E, U+2060 to U+206F, U+FEFF).
- **Pages of others**: a POST needs a token that only a page of the radio shows, and
  Origin and Referer, if sent, of the radio. The token of guests is not that of
  the configuration. The Host header must be the radio's.
- Nothing written is a command: chat and board call neither the scripts nor the
  settings.
- Reading marks a name as present, nothing else.
- Connections: 3 at a time on each network, one request each; who is slow is
  dropped after 10 s. More than 3 at once wait for their turn, their PC asks again after
  a second.

## Guest counter and game

`net_page_about` shows what radio this is and how often its first page was opened. The count
is kept in `/msg/visits.bin`, written every half hour at most.

`net_page_games`: noughts and crosses, played by the browser alone, and a number
from 1 to 100 that the radio thinks of and all visitors guess together, which
also works without scripts and by radio.

## Sizes

Flash, `openrtx_mduv3x0p`: 16 216 bytes more than before. Of that the scripts are 301 bytes
(live rows), 984 (chat) and 955 (noughts and crosses), the style of all pages 430. The
clips for reading the new words aloud are a file, not in it.

| Heap | Bytes | While |
|---|---|---|
| Chat room | 2 004 | it is on and a network is |
| Notes that wait | 512 | there are some |
| Signal | 128 | its page is on and a network is |
| Satellites | 2 852 | somebody looked in the last 2 minutes |

Each, but for the notes, is left out while less than 8 KB are free. The static RAM grew
by 120 bytes. The host link thread needs at most 3 564 of its 4 096 bytes of
stack (3 452 before).

By radio: an answer of `chat.txt` without new lines has about 260 bytes, nearly
all of them the header, a line its own length.

