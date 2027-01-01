<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Networking

[Back to the guide](README.md)

The radio can carry data packets of the internet protocol (IP) over DMR and M17,
and can be a network card for a PC. This is slow: about 200 bytes a second in
DMR. It is good for short messages, status reports and tests.

Tested on a real radio: the network connection to a Linux PC with all that runs over
the cable, and on the air pings and data over M17. In DMR the radio answered
packets on the air and sent pings, but no second radio took part. Windows and macOS
were not tried.

## Addresses

Everything on the PC side is private, so no internet address is lost:

| Address on the PC | Who |
|---|---|
| 10.184.255.1 | your own radio, seen from the PC on its USB cable |
| 10.184.x.y | your PC, and other radios: x and y are the end of the DMR ID |
| 10.184.255.2 | the PC, while the radio has no DMR ID |

Only 10.184.x.y goes to the radio, the rest of 10.x stays with your home network.
To calculate it: divide the ID by 65536 and keep the rest; that rest / 256 is x,
what is left is y. Example: ID 1234567 is 10.184.214.135. This works by itself
with stations whose DMR ID starts like yours (the same country) and with those
heard lately; for others see the file below.

### Who is reached how

There are two networks, the cable and the air, and the radio stands between them.
**A radio and the PC on its cable share one DMR ID, so on the air they are one
address.** Only at the cable they are two.

```
        cable (USB)                      air (DMR or M17)
 PC A ================ radio A  - - - - - - - - - -  radio B ======== PC B
 10.184.214.135    10.184.255.1                     its own PC sees it as
                                                     10.184.255.1
 \_____ together 12.18.214.135 _____/      \____ together 12.18.214.136 ____/
         (ID 1234567)                               (ID 1234568)
```

| From | To | Type this | On the air |
|---|---|---|---|
| PC A | radio A | 10.184.255.1 | nothing is sent |
| PC A | station B | 10.184.214.136 | 12.18.214.135 to 12.18.214.136 |
| PC A | itself | 10.184.214.135 | nothing is sent |
| radio A, **Tools > Ping** | station B | the ID 1234568, or 12.18.214.136 | the same |
| station B | station A | 10.184.214.135 on PC B, the ID on radio B | 12.18.214.136 to 12.18.214.135 |

Who answers at station B, the radio or the PC behind it?

| Radio B | Who answers |
|---|---|
| USB Network is **not** open | radio B itself: ping with *Answer pings*, page and services with [By radio](#by-radio) > *Answer* |
| USB Network is open | PC B, as delivered. The radio only passes packets on; PC B answers only with *USB net TX* on |

The second line can be changed at radio B, in **USB Network > By radio > While PC
is on**. *Answer* has to be on too:

| While PC is on | At the ID of station B | At the second ID |
|---|---|---|
| **PC** (as delivered) | PC B, for everything | not used |
| **Services** | radio B for its page and the other services that are on; PC B for all the rest, also ping | not used |
| **Second ID** | PC B, for everything | radio B: its services and ping |

- With **Services** nothing else has to be set. But a web server on PC B cannot be
  reached by radio at port 80 then; use another port for it, as 8080.
- With **Second ID** the radio has an address of its own. Type the ID in *By radio >
  Second ID*. It must be one that you own, not the ID of another station. The
  services are then always there, also with USB Network closed, and no longer at
  the first ID. Calls and texts still go to the first ID.
- Each packet has one receiver, the radio or the PC. Nothing is answered twice.
- `rtxctl.py` by radio to radio B works only while USB Network is closed there.

**All addresses at a glance:** **Tools > All addresses** or **USB Network > All
addresses** on the radio, `rtxctl.py net` on the PC. It sends nothing.

```
At the cable:
  Radio           10.184.255.1
  PC              10.184.214.135
On the air:
  ID              12.18.214.135
  Answers         Both
  Ping            PC
PC by Addresses:
  10.             10.184.214.135
  12.ID           12.18.214.135
Services of the radio:
  Web page 80     Both
  Command 23      Off
  Chat 87         Off
  Tests 7-123     Both
  Host link 4007  Cable
  Status 4008     Off
```

*Answers* is who can answer other stations at your ID, *Ping* who answers a ping.
*PC by Addresses* is the PC with each choice of *Addresses*, see below. A service is
**Off**, or there at the **Cable**, on the **Air**, or **Both**. **Waits**: it is
on, but USB Network is closed and the channel is not for it.

- **10.184.255.1 is always the radio on your own cable**, on every PC. Nobody
  else can reach a radio by it, and it never goes on the air.
- PC and radio have different addresses at the cable, so a PC always reaches its
  own radio, whatever happens on the air.
- While USB Network is open, others reach the page of that radio only with *While PC
  is on* at *Services* or *Second ID*. Without that, leave USB Network.
- Other computers in your home network reach neither the radio nor the air: the PC
  passes nothing on unless you set up routing on it.
- The internet of the PC stays as it was; no packet from the air gets there.
- For a station whose ID begins differently from yours (another country), and that
  was not heard lately, write a line in `/config/hosts.txt`, see below.

### On the air, and other addresses

Inside the radio packets, radio N is **12.N**, as other DMR radios expect it, the
ID written as three numbers: 1234567 is 12.18.214.135. The radio changes the
addresses at the cable. A talkgroup is 225.x.x.x in M17.

**USB Network > Addresses** chooses what the PC sees:

- **10.184**: as above, the choice as delivered.
- **12.ID**: the same addresses as on the air, the radio itself is 12.255.255.1.
  12.x are real addresses on the internet, of AT&T: while the radio is connected,
  that PC cannot reach them.
- **Own**: the address you type in **Own IP**, as `44.1.2.3/24` (`*` is the
  dot, `#` the slash). The radio is the last address of that network, here
  44.1.2.254. Any address is taken. Addresses that start with 44 are given to
  licensed amateurs one by one, and an ISM band does not change that.

Stations with other addresses go into the file `/config/hosts.txt`, one in a
line, at most 32:

```
44.1.2.4 2308094   # my second radio
```

On the air it stays 12.x, so the other end needs no change. The settings count
from the next start of USB Network.

In M17 the DMR ID is used too. A callsign cannot be made into an address.

## USB Network

**Menu > USB Network** makes the radio a network card for the PC. The PC gets its
address by itself.

1. Set the DMR ID.
2. Choose a DMR or M17 channel on which data is allowed. Set the lowest power
   that works.
3. Open **USB Network** on the radio.
4. On the PC: `ping 10.184.255.1`. Your own radio answers. Nothing is
   transmitted.
5. To send to other stations turn on **Settings > DMR Extras > USB net TX**. This
   also counts for M17. **Every packet to a 10.184.x.y address is then
   transmitted.** *Confirmed* asks the other radio to acknowledge.

If the other radio saves battery by sleeping between calls, set **Settings > DMR
Extras > Preamble** to 8 or more: these bursts keep it awake for the packet.
Texts and files sent in DMR use it too.

Rules of the radio:

- It waits up to 10 s for a quiet channel, then drops the packet.
- Six packets wait at most. The largest packet has 500 bytes.
- Broadcasts and packets to talkgroups are not sent.
- The PC gets no gateway and no name server, so its internet stays as it was.

**Back** returns to the serial port.

### Commands over the network

`rtxctl.py` works in this mode too. Say `--port udp`:

```
scripts/rtxctl.py --port udp status
```

It needs the **network password**: set it in **USB Network > Password** on the
radio. `rtxctl.py` asks for it, or takes it from `OPENRTX_PASSWORD` or from the
file named in `OPENRTX_PASSWORD_FILE`. Without a password on the radio only
`ping` works this way. They are proven, not encrypted: a computer between the PC and
the radio could read them. The serial port asks for no password.

With the **Read password** `rtxctl.py` can ask for the status, the memory, the
files, the channels and the log. Anything else is refused (EACCES). A new login
ends the one before.

The settings files, which hold the passwords as text, and the raw flash cannot be
read this way.

## Web page and test services

The radio has a small web server and some test services, on the USB cable.
Everything is **off** as delivered. In **USB Network**:

| Entry | Meaning |
|---|---|
| Services | Off; Page: the web page; Page, test: also echo, discard, daytime, chargen and SNTP |
| Page may change | forms on the page work: frequency, mode, some settings. Needs the password |
| Password | 6 to 20 characters. Press Enter, type, press Enter. Empty removes it |
| Read password | a second one to give to others: they see what your password shows and change nothing. It needs *Password* to be set |
| Web pages | one switch for each thing the page may show |
| Edit files | change text files on the page, see below. Off as delivered |
| Writing | who may write in the chat and on the board: nobody, who knows the password, or everyone |

Then open `http://10.184.255.1/` on the PC. Without any switch it shows the
channel, the signal and the clock. With a password set, all else asks for it: any
user name, and your password. "Locked" at a switch means that this page stays
closed until there is a password: position, messages, calls, log, contacts,
recordings, pictures, scripts, configuration, all files, APRS stations, pager
messages, sensors, satellites.

The pages of what was heard and the status renew themselves every 5 seconds. All
fit a narrow screen.

- **Own pages**: put them into `/www` on the radio with USB Files, and turn on
  the switch for it. `/www/index.html` becomes the first page.
- **Pages made by a script**: `/www/NAME.rtx`. Examples are in
  `scripts/examples/www/` and in [the demo](demo.md).
- **Chat**: a room for any number of people in the browser. Type a name, then
  write. It is the same room as *Group messages*, and you take part on the radio
  with **Tools > Terminal > Kind: Own chat**. The last lines stay in the radio's
  memory until it is switched off.
- **Message board**: 64 notes of 100 characters; the oldest go. With the password each
  has a *Delete* button. Notes are written to the flash a minute later: switch
  the radio off with its knob, not by taking the battery out.
- **Writing > Everyone** lets people without the password into these two pages, and
  only these. They can write there and nothing else: neither transmit nor change
  the radio. Eight chat lines or four notes at once, then they have to wait.
  A name proves nothing; notes written with the password are marked "owner".
- **Signal**: the last 4 minutes as a line, and the band scope while it is open on the
  radio. **Satellites** needs files in `/sat`, the clock and a position.
- **Edit files**: with this switch, *Page may change* and the page *All files* on, and
  the password, each text file up to 8000 bytes has an *edit* link in the list of
  files, and the first page a link to open one by its name, or a new one. Settings
  and keys stay closed. It works at the cable only, and over plain HTTP: who
  listens on the PC's side sees the text. Whoever has the password can then also
  change your scripts.
- **Games**: noughts and crosses, and a number all visitors guess together.
- **About** counts how often the first page was opened.
- Nothing on the page transmits, presses the PTT or writes the codeplug.
- A copy of a settings file under another name is a file like any other, and the
  files page shows it.

Test services: `nc 10.184.255.1 13` (time), `nc 10.184.255.1 7` (echo),
`ntpdate -q 10.184.255.1`. Details and limits are in
[the specification](../specs/net-services.md).

The page with login, files and board, echo, time and SNTP were tested on the radio
with a Linux PC. Pages made by scripts were tested by programs only. Windows and
macOS were not tried.

### By radio

Other stations can open the same page over DMR or M17, if you allow it in **USB
Network > By radio**. No screen has to stay open for it.

**With *Answer* on, your radio transmits by itself**, whenever somebody asks its
DMR ID, also when you are not there. Switch it on only where that is allowed, and
with an antenna connected.

| Entry | Meaning |
|---|---|
| Answer | the services answer by radio |
| Changes | forms work by radio too; *Page may change* has to be on as well |
| Writing | who may write in the chat and on the board by radio, *Nobody* as delivered |
| Host link | `rtxctl.py` by radio, to read and, with *Changes*, to set the channel. Needs the password |
| Refusals | also answer that something is closed |
| Contacts only | only for DMR IDs in the contacts. An ID is easily forged |
| Longest answer, Share of time | 10 s and 10 % of the time as delivered |
| While PC is on, Second ID | who answers while USB Network is open, see [above](#who-is-reached-how) |

At the other end: a radio with a PC in USB Network, **USB net TX** on, the same
channel. There open `http://10.184.x.y/` with the address of your ID. The first page
takes about 15 to 20 s, a long list a minute. `rtxctl.py -p udp:10.184.x.y status`
takes about 10 s.

- While USB Network is open on your radio, the PC has the ID and the radio does
  not answer by radio, unless you choose another *While PC is on*.
- Everybody can hear it, also the pages. Your password is not sent, but who
  records a login can try passwords at home. Take a random one of 12 characters
  or more.
- After the share of time is used up the radio is silent for some minutes.

Pings between the radio and a pager work on the air over M17. **A whole web page by
radio did not arrive yet**: the pager got the question for the login, not the page
after it. The fault is being looked for in the pager. Try it before you count on it.

## The radio as a client

The radio can also use the network itself. In **Menu > Tools**:

| Entry | Purpose |
|---|---|
| Web pages | a small text browser |
| Terminal | Telnet, TCP or UDP to another station or computer, and the radio's own chat |
| IRC | one channel of an IRC server |

Each has the row **Network**. Enter changes it:

- **Radio (TX)**: other stations, over the DMR or M17 channel you are on. Type a
  DMR ID as the address. **Everything is transmitted**: opening a page, each line
  you send, and the acknowledgements of what you receive. It starts only when you
  press a key. In IRC the radio also answers the server's PING while the screen is
  open. The limits *Longest answer* and *Share of time* count here too; when the
  time is used up, the screen says that it waits. TX locks count as well.
- **PC**: over the USB cable, nothing is transmitted. The screen turns USB
  Network on and off by itself, so `rtxctl.py` on the serial port does not work
  meanwhile.

By radio 160 bytes take 0.6 s at best, a page of 2000 characters about half a
minute. The other end needs *Answer* on, see [By radio](#by-radio).

None of it is encrypted. The browser cannot open `https` pages, which most
websites are now. **Never type a password that you use elsewhere** into the
terminal or into a form.

### Keys

- **Typing**: as in a message. `#` changes between letters and numbers, Esc
  deletes, holding Esc leaves, Enter is done.
- **Web pages**: up and down move through the text and its links and fields,
  Enter opens or fills in the chosen one, Esc goes back, holding Esc closes. `0`
  is the next part of a long page, `1` loads again, `*` types an address, `#` adds
  a bookmark. In the list `*` removes a bookmark. They are in
  `/config/bookmarks.txt`, one in a line: the address, a space, the name.
  `file:/www/index.html` shows a page stored on the radio.
- **Terminal, IRC**: Enter or a key types a line, Enter sends it. Up and down
  scroll. Hold Esc to end.
- In the terminal's **Host**, a port follows a colon (`*` twice, while typing letters): `10.184.55.92:4000`. Without
  one it is 23, for IRC 6667.
- **IRC** also takes `/me`, `/msg NICK TEXT`, `/nick`, `/join`, `/quit`.

### Through the PC to the internet

The PC itself is reached at once, at its 10.184.x.y address. For more it has to
pass the packets on. On Linux, until the next restart:

```
sudo sysctl net.ipv4.ip_forward=1
sudo iptables -t nat -A POSTROUTING -s 10.184.255.1 -j MASQUERADE
sudo iptables -I FORWARD -s 10.184.255.1 -j ACCEPT
sudo iptables -I FORWARD -d 10.184.255.1 -j ACCEPT
```

With another choice in **Addresses** use that address of the radio. For names such
as `example.org` set **USB Network > Name search** to a DNS server, as 1.1.1.1.
Empty, the radio asks the PC, which works only if a DNS server runs there. By
radio names work only if you enter a station that answers them; numbers always
work.

### Command line and chat

Two more servers of the radio, in **USB Network**, both off as delivered. They do
not need *Services* on. By radio they also need *By radio > Answer*, and your
radio then transmits by itself.

**Command line** (`telnet 10.184.255.1`) needs the network password:

- *Safe*: the radio sends a random number and takes only the right answer to it.
  The radio's own Terminal gives it when you type the password, and so does
  `rtxctl.py -p udp nc --shell 10.184.255.1 23` on the PC. The password itself is
  not sent.
- *Password*: any telnet program can log in by typing the password. **Everybody
  between the two can read it.** By radio this is never accepted.
- `help` lists the commands: `status`, `get`, `config set`, `freq`, `mode` and a
  few more, the same that the web page may use. *Page may change* has to be on
  for changes. By radio there is only `status`.
- The login proves who you are at its start only. Somebody who controls the
  network between can take over the connection. Whoever records a login can try
  passwords at home: take a long random one.

**Group messages** is a chat room at port 87: `telnet 10.184.255.1 87`. Type a
name, then lines. **It has no password.** `/who` lists who is there, `/quit`
leaves. You take part on the radio with **Terminal > Kind: Own chat**. Three
connections at most, web pages included; for more people use the *Chat* page.
Nothing is written to the flash. By radio each line is
transmitted once for each station in the room.

### From the PC, by radio

`rtxctl.py nc 1234567 23` uses the serial port to open a connection from your
radio to another station, and `--udp` sends a datagram for each line. It
transmits. With `-p udp`, `nc` is an ordinary connection of the PC over USB
Network instead. To your own radio, 10.184.255.1, nothing goes on the air.

Browser, terminal, IRC, chat room and command line were tested on the radio against
servers on a Linux PC, at the cable. By radio they were tested between simulated
radios only.

## What reaches what

"Control" is the full set of commands of `rtxctl.py`: settings, files, codeplug,
keys, screenshots, PTT, scripts.

| | Control | Files | Texts | IP packets |
|---|---|---|---|---|
| USB serial port | yes | yes | send, read | through `rtxctl.py tun` |
| UDP over USB Network | yes | yes | send, read | the PC is on the network itself |
| USB Files (MTP) | no | yes | no | no |
| DMR channel | **no**, but see [By radio](#by-radio) | [file transfer](messages.md#files-between-two-radios) only | DMR texts, not over IP | yes |
| M17 channel, modified radios | **no**, as DMR | file transfer only | M17 texts, not over IP | yes |
| APRS, RTTY, POCSAG, mesh | **no** | no | yes | no |
| KISS | no | no | APRS frames | no |
| Script on the radio | [allowed commands](scripts.md#commands) only | send one by file transfer | send, react | no |

So as delivered **nobody can control your radio over the air**. What others can make the radio
do is limited to this, each with its own setting that is off as delivered:

- answer a ping, a data packet, a radio check, a call alert, an APRS message or a
  question for its status,
- receive a file into `/inbox`,
- show its web page, and with your password change the channel or a setting,
- relay an APRS or mesh packet,
- trigger one of your scripts with a message, if you wrote it to do so.

None of these modes proves who the sender is, only the network password does.
Nothing is encrypted but [texts](messages.md#encrypted-texts), if you turn it on.

## Ping and Packets heard

**Menu > Tools > Ping** tests a link without a PC. Type the DMR ID or the address
(`*` is the dot), choose the number of pings and their size, then **Start (TX)**.
The channel must be DMR or M17. After 10 s without an answer a ping counts as
lost.

The other end answers if it is

- a radio with **Settings > DMR Extras > Answer pings: On**, or
- a PC with USB Network or `rtxctl.py tun`, with sending allowed there.

**Packets heard** lists the last four data packets on the channel, from and to
anybody. It only receives.

## Status by radio

**Menu > Tools > Status by radio** asks another OpenRTX radio how it is, for
example one left at a site. The channel must be DMR or M17, on both sides.

On the radio to be asked, choose at **Answer**:

- **Off**, as delivered.
- **Status**: anyone who asks gets the mode and how long it has been on.
- **All**: also battery and position, for who knows its network password
  (**USB Network > Password**). Set the same one in both radios.

It then **transmits by itself** when it is asked, within the limits of *By radio*.
The rest of *By radio* can stay off.

On the radio that asks, type the DMR ID, choose Status or All, then
**Start (TX)**. The password itself is never sent. The answer is not encrypted:
**everyone on the channel can read the position.**

Tried on the air in M17: a radio with *Status* answered a pager. *All* and the
screen that asks were tested by programs only.

## rtxctl.py tun

The same network through the serial port, on Linux only. It needs `sudo` because
it makes a network interface.

```
sudo scripts/rtxctl.py tun --rx-only
sudo scripts/rtxctl.py tun --group 91
```

- Here the addresses are those of the air: radio N is **12.N**, as 12.18.214.135,
  not 10.184.x.y. While it runs the PC cannot reach the real 12.x addresses.
- Without `--rx-only` every packet to a 12.x address of a radio is transmitted.
- `--group 91` also sends packets for 12.0.0.91 to the talkgroup 91.
- `--confirmed` asks for acknowledgements, `--rate` sets the coding.
- The interface is `dmr0`. End it with Ctrl-C.

## M17 speeds

**Settings > M17 > IP Speed** sends packets 1.3 to 5 times faster, or picks the
speed by itself (Auto, needs confirmed packets). **Only this firmware reads
them**, and neither they nor confirmed M17 packets were tried on the air. Leave it
at M17 for other radios.

## KISS, for APRS programs

Programs such as Xastir, Direwolf's tools or APRSdroid can use the radio as an
APRS modem.

```
scripts/rtxctl.py kiss --aprs
```

This prints the name of a serial port and opens the network port 8001 on this PC.
Enter one of them in the program as a KISS device. `--aprs` switches the radio
to APRS.

- **Settings > APRS > KISS serial: On** lets a program use the radio's own serial
  port directly, without `rtxctl.py`.
- The program can transmit only if **KISS TX** is on.
- Only APRS frames (UI frames) are carried, no connected packet radio.

## Hotspot

A hotspot program on the PC can use the radio as its modem, in System Fusion and
D-STAR. The radio needs the audio modification. **Not tried yet**, neither with
such a program nor on the air.

```
scripts/rtxctl.py mmdvm --mode ysf
```

This prints the name of a serial port. Enter it in the program as an MMDVM modem,
and switch on System Fusion there (`--mode dstar`: D-STAR). `--pty-link PATH`
gives the port a name that stays.

- One mode at a time, the one the radio is in. No DMR: the radio's DMR chip does
  not give away the frames such a program needs.
- The program receives at once. It transmits only if **Tools > More tools > Relay
  > Hotspot TX** is on. **You are responsible for what it transmits**: use a
  frequency where that is allowed, and low power.
- **Longest TX** and **Share of time** in the same menu hold for it, too, and the
  PTT comes first.
- The protocol is that of a description from 2015. A newer program may ask for
  more than it has, and refuse this modem.

## Quick test without a second radio

1. `ping 10.184.255.1` in USB Network: the cable side works.
2. **Packets heard** on a busy data channel: receiving works.
3. A ping to a second station, or a second radio, is the only test of the air
   side. Use an antenna or a dummy load, the lowest power, and a frequency where
   you may send.
