<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Old multiplayer games over the radio link

Can two (or more) PCs play multiplayer games of about 1980-2000 through
MD-UV390 radios running this firmware, and which ones? Research only, written
2026-12-30.

Each value carries its origin:

- **[M]** measured here, **[D]** documented in a source, **[C]** calculated
  from code or documents, **[A]** assumed.
- File and line references are to the local branch `mduv3x0p` at `d89d95e5`.
- **No data mode of this project has been tried between two radios on the
  air.** Every speed and delay over the air below is therefore [C] at best.

## 1. Verdict

**Turn-based and text games: yes.** Moves, orders and lines of text are small,
and a delay of one to three seconds a turn does not matter. IP over DMR exists
now; IP over M17 is being written and is about twice as fast. Play-by-file
games (VGA Planets) need the least new software, text games over a line-based
bridge come next.

**Real-time games: no with any mode that exists today.** Doom, Duke Nukem 3D,
Command & Conquer, Warcraft II and QuakeWorld all expect both sides to talk
several to dozens of times a second. These radios take turns, and one exchange
takes about 0.8-1.3 s.

With modes that do not exist yet:

- **Faster "turbo" modes** (same way of taking turns, more bits): an exchange
  still takes about 0.4-0.5 s at best. Red Alert, and perhaps other strategy
  games that adapt to delay, become *possible but sluggish*. Doom would only be
  a demonstration. QuakeWorld and Duke stay out of reach.
- **A fast alternating mode** (both radios send a short burst every 60 ms):
  Doom for two players becomes *plausible*, although this mode carries no more
  bits than DMR does. It depends on one unknown: whether the radio can receive
  between its own bursts.

So the limit is **the time to turn the link round, not the bit rate**.

## 2. Modes

### 2.1 How the numbers are made

- **One way** is the time from "the channel is free" until the packet is
  decoded, for a 64-byte IP packet (36 bytes of game data in UDP).
- **Round trip** is a 64-byte packet each way, with 30 ms [A] of processing at
  each end. The second value adds the check for a quiet channel that USB
  Network and `rtxctl.py tun` make before each packet: two looks 0.2 s apart
  (`openrtx/src/core/netbridge.c:23-24`, `scripts/rtxctl.py:1595`).
- **Throughput** is for one direction while the other is silent. All modes are
  half duplex, so **both directions share it**: with equal traffic each side
  gets less than half.

Fixed costs of a transmission outside DMR: a 50 ms wait before the transmitter
is switched on (`platform/drivers/baseband/radio_UV3x0.cpp:939`), then the
preamble: 160 ms in M17 (`openrtx/src/protocols/M17/Modulator.cpp:134`), 50 flag
bytes or 333 ms in APRS (`openrtx/include/rtx/OpMode_APRS.hpp:70`).

### 2.2 Modes that can carry packets

| Mode | State | Air interface | Protection | Largest packet | Throughput, one way | 64 B one way | Round trip (with channel check) |
|---|---|---|---|---|---|---|---|
| **APRS / AX.25** | works, all radios | AFSK 1200 bit/s in FM, set up at 25 kHz | checksum only, no repeat | 256 B, broadcast frames only (`docs/specs/kiss-tnc.md:37-39`) | 110 B/s [C] | 0.98 s [C] | 2.0 s (KISS has no channel check) [C] |
| **DMR data, rate 1/2** | works on PC tests | 4FSK 4800 sym/s, 12.5 kHz, a burst every 60 ms | block code, CRC-32 | 500 B | 194 B/s [C] | 0.42 s | 0.9 s (1.3 s) [C] |
| **DMR data, rate 3/4** | as above, used with repeats | same | trellis, lost blocks sent again | 500 B | 290 B/s before answers [C] | 0.30 s | 0.7 s (1.1 s) [C] |
| **DMR data, rate 1** | as above | same | none but checksums | 500 B | 380 B/s before answers [C] | 0.24 s | 0.5 s (0.9 s) [C] |
| **M17 text packets** | works in the emulator | 4FSK 4800 sym/s, receiver set to 25 kHz | convolutional code, CRC-16 | 64 characters | not useful for IP | - | - |
| **M17 packets with IP** | **being written**, not merged | same | same | 500 B planned; the mode allows 823 B [D] | 440 B/s [C] | 0.37 s | 0.8 s (1.2 s) [C] |
| **PC sound card modem** | radio side exists (USB sound card, PTT) | whatever a PC program makes; stock radios receive about 300-3000 Hz [M] (`docs/hardware-facts.md:59`) | the program's | the program's | 1200 bit/s AFSK: as APRS | as APRS or worse | as APRS or worse |

The DMR times for a 500-byte packet agree with the project's own table: 2.6,
2.0 and 1.5 s at the three rates, the last two with confirmed framing
(`docs/specs/ip-over-dmr.md:131-133`). Confirmed packets add an answer, sent
120 ms after the packet (`openrtx/src/rtx/OpMode_DMR.cpp:149`), so their real
throughput is lower than shown.

M17's packet size and its identifier for IPv4 (0x04) are in the
[M17 specification](https://m17project.org/wp-content/uploads/2025/11/M17_spec.pdf),
section 3.6 and table 3.5.

**Radio needed.** M17 needs the hardware modification that brings the
receiver's flat signal to the processor
(`platform/targets/MD-UV3x0/hwconfig.h:60`), or the optional path through the
radio's own modem. APRS and DMR need no modification.

### 2.3 Potential modes

**Update, later on 2026-12-30:** T1 to T3 were built as "IP Speed" of the M17
mode (`docs/specs/m17-fast.md`, `mduv3x0p` from 78e8ec0d), up to 5 times M17:
12000 symbols/s, 8 levels, 126 bytes a frame, 3150 B/s within frames [C]. In a
simulated FM channel [C], 2.6 times needs about 4 dB more signal than M17 and
5 times about 13 dB. A packet of 64 B takes 0.21 s one way with the 40 ms
preamble [C], the same as T1 and T2: the start of the transmission takes the
time. The verdict therefore stands. Whether the radio passes 9600 and 12000
symbols/s is not measured. The table shows the estimates made before. G3RUH and
TDD do not exist.

When this was written none existed. All values are [C] from an assumed design, and the
assumption that the radio's transmit and receive path carries the signal
cleanly is [A].

| Mode | Idea | Throughput, one way | 64 B one way | Round trip without channel check | What could stop it |
|---|---|---|---|---|---|
| **T1**: 4FSK, light coding | M17's signal, 34 instead of 25 bytes a frame, 40 ms preamble | 650 B/s | 0.21 s | 0.48 s | needs a stronger signal than M17 |
| **T2**: 8FSK, 4800 sym/s | 3 bits a symbol, 51 bytes a frame | 880 B/s | 0.21 s | 0.48 s | level accuracy of transmitter and receiver |
| **T3**: 4FSK, 9600 sym/s | twice the symbol rate, 69 bytes a frame, 25 kHz | 1000 B/s (1260 with 820 B packets) | 0.17 s | 0.40 s | modified radio only; the path's quality above 3 kHz is not measured |
| **9600 bit/s packet (G3RUH)** | the usual amateur packet mode | up to about 700 B/s [A] | about 0.2 s [A] | about 0.5 s [A] | same path question as T3; interoperates with other equipment |
| **TDD**: fast alternating bursts | each radio sends one 30 ms burst every 60 ms, in turn, kept in step for the whole game | 200 (rate 1/2) to 400 B/s (rate 1), **in each direction at once** | does not fit one burst: 12-24 bytes each | **about 0.12-0.18 s** | whether the radio can receive between its own bursts |

Notes:

- T1 to T3 hardly differ in delay: most of a short transmission is the switch-on
  wait, preamble and header, about 130 ms, not data.
- The radio's own modem sends only at 4800 symbols/s with four levels
  (`docs/hardware-facts.md:68`) and its receive copy passes only up to 2750 Hz
  (`docs/hardware-facts.md:60`). T2 and T3 must use the processor's own
  modulator, which works at 48 kHz on transmit
  (`openrtx/include/protocols/M17/Modulator.hpp:127`) and 24 kHz on receive
  (`openrtx/include/protocols/M17/Demodulator.hpp:199`). T3 needs a higher
  receive rate.
- TDD copies the time structure of DMR, where each radio's power amplifier is
  already keyed per burst. No source was found that shows this radio chip
  sending and receiving in alternate slots on one frequency.

### 2.4 Modes that do not fit

| Mode | Why |
|---|---|
| FM, DMR, DMR2 and M17 voice, YSF | speech only here; no data channel is offered to a PC |
| POCSAG (512, 1200, 2400 bit/s) | paging, one way, short messages. 2400 is refused on receive without the modification (`docs/specs/stock-rx-tap.md:39`). Moves by pager would work by hand |
| RTTY, CW, Hell, DTMF | a few characters a second. Enough for typed chess moves, not for a program |
| OOK, MDC1200, FleetSync, selcall | short codes or IDs only |
| SSTV | pictures: over a minute each |
| D-STAR | a specification only (`docs/specs/dstar.md`) |
| Mesh messages | text over several hops: slower than one hop, chat and chess only |

### 2.5 The cable is not the limit

Speed between PC and radio is a separate matter, and far above the air speed:

- Host link over USB serial: about 10 kB/s with the old script [M]; hundreds of
  kB/s expected with the new one (`docs/progress/fast-backup.md:9`, estimate in
  the same file).
- USB Network: 118 KB read over UDP in 4 s, about 30 kB/s [M]
  (`docs/specs/ip-over-dmr.md:211`).

A 115200 baud setting in a game changes nothing on the air.

### 2.6 Lost packets

One bad frame loses the whole packet, so long packets suffer most [C]:

| Chance that a frame is bad | 64 B in M17 (3 frames) | 500 B in M17 (21) | 500 B in DMR 1/2 (43) |
|---|---|---|---|
| 1 % | 3 % lost | 19 % | 35 % |
| 5 % | 14 % | 66 % | 89 % |

- Only confirmed DMR data repeats by itself, and only the missing blocks. Up to
  four transmissions, 3 s for each answer (`docs/specs/ip-over-dmr.md`, stage 2).
- Everything else leaves repeating to the game or to TCP. A repeat costs at
  least one more round trip, so one loss freezes a lockstep game for 1-2 s.
- Two radios sending at the same moment lose both packets. A game in which both
  sides talk at will causes this constantly; the channel check only reduces it.

The actual loss rate is unknown.

## 3. Games

### 3.1 What the sources say

**Doom** (1993, 2-4 players). Every player sends its input for each of 35 steps
a second, and nobody moves until all inputs are in. An input is 8 bytes
([d_ticcmd.h](https://github.com/id-Software/DOOM/blob/master/linuxdoom-1.10/d_ticcmd.h));
a packet adds 8 bytes. That is 280 B/s of input and 560 B/s with a packet per
step, each way [C]. Lost steps are asked for again. A player may run only 5
steps ahead of the slowest
([d_net.c](https://github.com/id-Software/DOOM/blob/master/linuxdoom-1.10/d_net.c),
`BACKUPTICS/2-1`): **143 ms**, or 286, 429 and 571 ms when each input lasts 2, 3
or 4 steps (`ticdup`) [C]. The serial driver offers 9600 baud and up
([SERSETUP.C](https://github.com/id-Software/DOOM/blob/master/sersrc/SERSETUP.C)).
A replacement driver's manual:
["You need 9600 baud or greater! At 4800 baud it's like molasses"](https://discmaster.textfiles.com/view/11271/Mega%20Doom%201.iso/utils/dmbnu/sersetup.txt).

**Duke Nukem 3D** (1996, up to 8). Lockstep with 40 moves a second; the first
player collects all moves and sends them out
([GAME.C](https://github.com/videogamepreservation/dukenukem3d/blob/master/SRC/GAME.C),
`MOVESPERSECOND`). Only changed fields are sent, so packets are small, but there
are many. A listing asks for a
[14.4 kbit/s modem](https://www.computerhope.com/games/games/duke3d.htm).

**Command & Conquer: Red Alert** (1996; 2 by modem, 8 by IPX). Orders are
planned ahead, and the game **computes how far ahead from the measured round
trip** ([QUEUE.CPP](https://github.com/electronicarts/CnC_Red_Alert/blob/main/CODE/QUEUE.CPP),
`MaxAhead`). Packets go out every few frames with several frames of orders in
each. The DOS version offers 9600 baud and up
([NULLDLG.CPP](https://github.com/electronicarts/CnC_Red_Alert/blob/main/CODE/NULLDLG.CPP)).
Bytes per second: not found.

**Warcraft II** (1995; 2 by modem or cable, 8 by IPX). The box asks for
[14.4 kbit/s](https://www.blizzplanet.com/blog/comments/warcraft_ii_tides_of_darkness___system_requirements);
the later edition's
[manual](http://ftp.blizzard.com/pub/misc/Warcraft%202%20Battlenet%20edition.PDF)
suggests starting at 9600 when a connection fails. Tolerated delay: not found.

**Age of Empires** (1997, 8 players). Lockstep in turns of typically 200 ms,
which grow with the delay. Its authors:
[250 ms of command delay was not noticed, 250-500 ms was very playable, more was
noticeable; steady delay matters more than short delay](https://www.gamedeveloper.com/programming/1500-archers-on-a-28-8-network-programming-in-age-of-empires-and-beyond).
Built for a 28.8 kbit/s modem. This is the best figure found for strategy games
in general.

**QuakeWorld** (1996, client and server, UDP). The client predicts its own
movement and accepts lost packets, but asks for
[2500 B/s by default](https://github.com/id-Software/Quake/blob/master/QW/client/cl_main.c)
and sends at least 30 packets a second (same file, `max(30.0, ...)`). Each
command packet repeats the last inputs to cover losses.

**Modem Wars** (1988, 2 players). Real-time, made for early modems:
[at least 300 baud](https://www.uvlist.net/game-19415-Modem+Wars), and players set
[1200 baud under DOSBox](https://www.dosbox.com/wiki/GAMES:Modem_Wars), which
also says it works only through a modem, not a null-modem cable. Tolerated
delay: not found.

**VGA Planets** (1992, up to 11 players). Played
[by files](https://en.wikipedia.org/wiki/VGA_Planets): the host sends each player
a result file, each player returns a turn file, by BBS or e-mail. File sizes:
not found.

**Heroes of Might and Magic II** (1996). Turn-based with
[network, modem and direct connection](https://www.vogons.org/viewtopic.php?p=79250);
a user reports very slow play over a serial link in DOSBox, not explained.
Bandwidth: not found.

**Text games.** Colossal Cave Adventure has been
[played over amateur packet radio](https://hackaday.com/2023/03/27/long-distance-gaming-over-packet-radio),
and a comment there mentions Zork and TradeWars on a packet BBS. A line typed is
up to 80 bytes, a full text screen 2000 [C].

### 3.2 Game table

"Available" is the best existing or nearly finished mode, IP over M17: 440 B/s
shared by both directions, round trip 0.8-1.2 s [C].

| Game | Players, transport | Needs: bandwidth | Needs: delay | Lost or late data | Best mode | Verdict | Main blocker |
|---|---|---|---|---|---|---|---|
| Chess by moves | 2, text or serial | about 10 B a move [A] | none, minutes | must be repeated | any | **yes** | none; already built in, radio to radio (`docs/specs/games.md:161-162`) |
| VGA Planets | 2-11, files | a file per turn; size unknown | none, hours | file transfer repeats | DMR now, M17 with IP later | **yes** | carrying the files by hand at first |
| Text adventures | 1 remote, terminal | 80 B in, up to 2 KB out: 5 s in M17, 10 s in DMR [C] | seconds | must be repeated | M17 with IP; DMR | **yes** | a line-based bridge |
| BBS door games | 1-2 at a time, terminal | as above; menus with colour cost more | seconds | must be repeated | M17 with IP; DMR | **yes, slowly** | single-key input: each key is a transmission |
| MUD | 2-10, TCP | about 100-500 B an event [A] | seconds; fights suffer | TCP repeats | M17 with IP | **2-3 players yes, more unlikely** | the server sends without being asked; several stations collide |
| Heroes of Might and Magic II | 2 by serial | not found | turn-based, but unknown timeouts | serial, assumes no loss | M17 with IP | **probably** | traffic during the other's turn unknown |
| Modem Wars | 2, modem | at most 120 B/s each way at 1200 baud [C] | not found | not found | M17 with IP, T1-T3, TDD | **if it tolerates 1 s: yes; if not: only TDD** | tolerance unknown |
| Red Alert | 2 serial, 8 IPX | not found; 9600 baud is the lowest offered | adapts itself | repeats by itself | T3, or TDD | **not today; sluggish with T1-T3** (orders 0.5-1 s late) | several packets a second each way |
| Warcraft II | 2 serial, 8 IPX | 14.4 kbit/s modem | not found | not found | T3, or TDD | **not today; unknown with T3** | as above, and no source to read |
| Age of Empires | 8, IP | 28.8 kbit/s modem | up to 500 ms is good | repeats by itself | T3 | **not today; at the edge with T3**, 2 players | 200 ms turns; needs a Windows PC or emulator |
| Doom | 2 serial, 4 IPX | 280-560 B/s each way | 143 ms, up to 571 at coarse control | asks again, game stops | **TDD** | **no; a demonstration with T3; plausible with TDD** | turning the link round |
| Duke Nukem 3D | 2 serial, 8 IPX | 14.4 kbit/s modem | not found; 40 exchanges a second | game stops | TDD with a special bridge | **no**; TDD at best doubtful | as Doom, without Doom's coarse setting |
| QuakeWorld | many, UDP | 2500 B/s down by default, at least 30 packets/s up | prediction hides some | tolerates loss | none | **no mode works** | both bandwidth and packets a second |

Why Doom with TDD: a 24-byte burst every 60 ms has to carry 2.1 steps of input,
17 bytes [C]. It fits, though with little to spare and only at rate 1, which has
no error correction. At rate 1/2 (12 bytes) the bridge has to compress inputs;
most of a player's inputs repeat the one before.

Why Doom with T3 is only a demonstration: one exchange of 2 frames each way
takes about 0.42 s [C]. That allows play only with an input every 4 steps, about
nine a second, and any lost packet stops the game.

## 4. What is possible where: the matrix

- **Y** yes, **s** works but slowly, **?** depends on something unknown,
  **d** demonstration only, **-** no.
- Columns to the right of the bar do not exist yet.

| Game | APRS | DMR 1/2 | DMR 3/4 | DMR 1 | M17 + IP | ‖ T1 | T2 | T3 | G3RUH | TDD |
|---|---|---|---|---|---|---|---|---|---|---|
| Chess, checkers, moves | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y |
| Play by file (VGA Planets) | s | Y | Y | Y | Y | Y | Y | Y | Y | Y |
| Text adventure, line by line | s | Y | Y | Y | Y | Y | Y | Y | Y | Y |
| BBS door, single keys | - | s | s | s | s | Y | Y | Y | Y | Y |
| MUD, 2-3 players | - | s | s | s | s | Y | Y | Y | Y | Y (2) |
| Turn-based by serial (Heroes II) | - | ? | ? | ? | ? | ? | ? | ? | ? | ? |
| Early modem (Modem Wars) | - | ? | ? | ? | ? | ? | ? | ? | ? | ? |
| Red Alert | - | - | - | - | - | s | s | s | s | ? |
| Warcraft II | - | - | - | - | - | ? | ? | ? | ? | ? |
| Age of Empires | - | - | - | - | - | ? | ? | ? | ? | ? |
| Doom, 2 players | - | - | - | - | - | - | - | d | d | ? |
| Doom, 3-4 players | - | - | - | - | - | - | - | - | - | - |
| Duke Nukem 3D | - | - | - | - | - | - | - | - | - | ? |
| QuakeWorld | - | - | - | - | - | - | - | - | - | - |

Modes left out, for every row: voice modes, SSTV, OOK and the ID codes are "-".
RTTY, CW, Hell, DTMF, POCSAG and mesh messages allow only chess, typed by hand.

Which radio can use which column:

| | APRS | DMR | M17 + IP | T1 | T2, T3, G3RUH | TDD |
|---|---|---|---|---|---|---|
| Stock radio | yes, reception to be checked | yes | only through the radio's own modem, not enabled | perhaps, same way | no | perhaps |
| Modified radio | yes | yes | yes | yes | perhaps, to be measured | perhaps |

Players: on one frequency everyone shares one channel. Every further player
lengthens each exchange, so real-time games stop at two.

## 5. PC side

### 5.1 What the project has

- **USB Network**: the radio appears as a network card; radio N is address 12.N,
  packets up to 500 bytes (longer ones in pieces), one radio at a time, no
  broadcast (`docs/specs/ip-over-dmr.md:154,174`). Sending is off until a setting
  allows it. Linux tried, Windows and macOS not (`:214`).
- **`rtxctl.py tun`**: the same on Linux through the host link.
- **`rtxctl.py kiss`**: a packet-radio modem for PC programs over APRS. It takes
  broadcast frames only and has no channel check
  (`docs/specs/kiss-tnc.md:39,98`), so packet BBS software that needs connections
  (BPQ) does not work with it.
- **File transfer** between radios over DMR, 240 bytes at a time with
  acknowledgements (`openrtx/include/protocols/data/filexfer.h:25`).
- **USB sound card and PTT**, for a PC program that is its own modem.

There is no virtual serial port that carries a byte stream over the air.

### 5.2 DOSBox

- `serial1=nullmodem` joins two copies over TCP, or over UDP with repeats
  (`sock:1`); `serial1=modem` answers dial commands with an address as the number
  ([DOSBox Staging](https://www.dosbox-staging.org/0.83/manual/networking/serial-ports/)).
- `IPXNET` carries IPX in UDP packets, one copy being the server
  ([DOSBox wiki](https://www.dosbox.com/wiki/Connectivity)).

Both therefore run over USB Network **without any new program**. Whether they
run well is another question: plain TCP answers every small piece of data, and
each answer turns the link round (`docs/feature-matrix.md:278`).

### 5.3 Per game

| Game | Between the game and the radio | Exists | Remaining work |
|---|---|---|---|
| VGA Planets | the turn files, sent with the radio's file transfer | yes | **none** by hand; small to automate |
| Chess on the radio | nothing | yes | none |
| Text adventure, BBS door | terminal, then a bridge that sends whole lines and whole screens, with repeats | IP link only | **small to medium** |
| MUD | telnet over USB Network; better with the same bridge | works in principle | small; medium with the bridge |
| Heroes II, Modem Wars | DOSBox null-modem or modem, then a serial bridge that gathers bytes and repeats | IP link and DOSBox | **medium** |
| Red Alert, Warcraft II | the same serial bridge, tuned to alternate strictly | as above | medium, plus a T mode (**large**) |
| Age of Empires | IP directly, or an IPX tunnel | IP link | small on the PC, plus a T mode (large) |
| Doom | own bridge that knows Doom's inputs, or a source port with an own transport | nothing | medium, plus TDD (**large**) |
| Duke, QuakeWorld | - | - | not worth starting |

One piece serves most rows: **a serial-over-radio bridge** that gathers bytes
for a moment, lets the two sides alternate, and repeats what was lost.

## 6. Biggest bottleneck

**Turning the link round.** With M17, a 36-byte game message takes 370 ms, of
which 120 ms is data [C]. Add the channel check and most of a second passes per
exchange, whatever the bit rate.

In order of effect for a game [C, for a 64-byte exchange]:

| Change | Round trip |
|---|---|
| M17 with IP, with channel check | 1.2 s |
| ... without the check (two known stations taking turns) | 0.8 s |
| ... and a 40 ms preamble, as the M17 specification has it | 0.56 s |
| ... and T3 instead of M17 | 0.40 s |
| TDD | 0.12-0.18 s |

A strict "your turn, my turn" rule and a short preamble gain more than 8FSK or
9600 symbols/s would.

## 7. Best first game

**VGA Planets**, by file: no timing at all, up to 11 players, and the parts
exist. The first test is one result file and one turn file over DMR.

**First interactive one: a text adventure** on one PC, played from the other. It
shows delay and loss plainly, needs only a small bridge, and amateurs have done
it before.

**Doom** is the one to aim for with new modes, since its source is public and its
needs are known exactly. Start it only after test 3 in section 9 succeeds.

## 8. Rules

**Country: not known, so this section is a list of questions, not permission.**

- **Licence-free, Europe, 433.05-434.79 MHz**
  ([CEPT Report 85](https://docdb.cept.org/download/4444), entries 44b and 45c):
  10 mW with at most 10 % transmitting time; or 434.04-434.79 MHz, 10 mW, up to
  100 % if the signal is no wider than 25 kHz. National rules may differ. These
  limits are for approved short-range devices; whether this radio may be used
  under them at all is open.
  - 10 % is 6 minutes an hour: enough for turn-based games, impossible for
    real-time ones. TDD transmits about half the time from each radio.
- **Amateur radio, United States**: at 70 cm up to 56 kbaud, or 100 kHz for
  unspecified codes; at 2 m 19.6 kbaud or 20 kHz
  ([47 CFR 97.307](https://www.law.cornell.edu/cfr/text/47/97.307)). All modes
  here fit. Messages must not be
  [encoded to obscure their meaning, for hire, or indecent](https://www.law.cornell.edu/cfr/text/47/97.113).
- **Encryption**: SSH, HTTPS and similar must not run over an amateur link. A PC
  with a network interface sends such things by itself; USB Network limits that
  by offering no route to the Internet. A game's own compact format is not
  meant to hide anything, but documenting the bridge's format is wise.
- **Content**: chat between players counts as amateur traffic. Whether playing a
  commercial game is acceptable was not found in any rule.
- **Identification**: M17 frames carry the callsign and DMR frames an ID. Whether
  a DMR ID is enough depends on the country.
- **Heat**: long transmitting at a high share was never tested on this radio.

## 9. Unknowns and the smallest test for each

| # | Unknown | Changes | Smallest test |
|---|---|---|---|
| 1 | Do DMR and M17 data work between two radios at all? | everything | two radios on a permitted frequency at lowest power: 100 pings of 32 and 472 bytes, count losses and times |
| 2 | Real time from "send" to signal, and from end of sending to being able to receive | all delays | the same pings, recorded with an SDR receiver |
| 3 | Can the radio receive between its own bursts? | TDD, so Doom | one radio sending a burst every 60 ms while an SDR transmits in the gaps; count what is received |
| 4 | Quality of the path above 3 kHz | T2, T3, G3RUH | send a 0-10 kHz tone sweep, record it with an SDR; then the reverse |
| 5 | Does Modem Wars tolerate a delay of 1 s? | its verdict: yes if it does, TDD only if not | two DOSBox copies on one PC with artificial delay (`tc netem`); no radio |
| 6 | The same for Heroes II, Red Alert, Warcraft II, Age of Empires, and their bytes per second | those rows | the same set-up, with 0.5, 1 and 2 s and 3 % loss, traffic recorded |
| 7 | Size of VGA Planets files | time per turn: 10 KB takes about 25 s in M17 and 1 min in DMR, before acknowledgements [C] | make one game, look at the files |
| 8 | USB Network on Windows | who can play | plug it in |
| 9 | Country, licence, band | what may be done at all | ask the operator |

Tests 5 to 7 need no radio and no transmission. Together they settle most of the
question marks in the matrix, so they come first.

## 10. Weak points of this report

- The needs of Warcraft II, Heroes II and Modem Wars rest on listings and forum
  posts, not on source code. The Computer Hope, Blizzplanet, UVList and
  Wikipedia pages were seen as search results only, not opened.
- Doom, Red Alert, Duke and QuakeWorld were read in their published source, but
  only the networking parts named above.
- The throughput of G3RUH and the coding of T1 to T3 are assumptions about modes
  nobody has designed yet.
