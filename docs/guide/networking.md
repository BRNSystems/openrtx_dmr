<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Networking

[Back to the guide](README.md)

The radio can carry data packets of the internet protocol (IP) over DMR and M17,
and can be a network card for a PC. This is slow: about 200 bytes a second in
DMR. It is good for short messages, status reports and tests.

It was tested between simulated radios. **On the air it is untested.** The
network connection between a Linux PC and the radio was tested on a real radio.
Windows and macOS were not tried.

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

The settings files, which hold the password as text, and the raw flash cannot be
read this way.

## Web page and test services

The radio has a small web server and some test services, on the USB cable.
Everything is **off** as delivered. In **USB Network**:

| Entry | Meaning |
|---|---|
| Services | Off; Page: the web page; Page, test: also echo, discard, daytime, chargen and SNTP |
| Page may change | forms on the page work: frequency, mode, some settings, message board. Needs the password |
| Password | 6 to 20 characters. Press Enter, type, press Enter. Empty removes it |
| Web pages | one switch for each thing the page may show |

Then open `http://10.184.255.1/` on the PC. Without any switch it shows the
channel, the signal and the clock. With a password set, all else asks for it: any
user name, and your password. "Locked" at a switch means that this page stays
closed until there is a password: position, messages, calls, log, contacts,
recordings, pictures, scripts, configuration, all files.

- **Own pages**: put them into `/www` on the radio with USB Files, and turn on
  the switch for it. `/www/index.html` becomes the first page.
- **Pages made by a script**: `/www/NAME.rtx`. Examples are in
  `scripts/examples/www/`.
- **Message board**: 32 notes of 100 characters, for whoever is on the network.
- Nothing on the page transmits, presses the PTT or writes the codeplug.
- A copy of a settings file under another name is a file like any other, and the
  files page shows it.

Test services: `nc 10.184.255.1 13` (time), `nc 10.184.255.1 7` (echo),
`ntpdate -q 10.184.255.1`. Details and limits are in
[the specification](../specs/net-services.md).

It was tested against Linux in a simulated network, **not yet on a radio**, nor
with Windows or macOS.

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
| Host link | `rtxctl.py` by radio, to read and, with *Changes*, to set the channel. Needs the password |
| Refusals | also answer that something is closed |
| Contacts only | only for DMR IDs in the contacts. An ID is easily forged |
| Longest answer, Share of time | 10 s and 10 % of the time as delivered |

At the other end: a radio with a PC in USB Network, **USB net TX** on, the same
channel. There open `http://10.184.x.y/` with the address of your ID. The first page
takes about 15 to 20 s, a long list a minute. `rtxctl.py -p udp:10.184.x.y status`
takes about 10 s.

- While USB Network is open on your radio, the PC has the ID and the radio does
  not answer by radio.
- Everybody can hear it, also the pages. Your password is not sent, but who
  records a login can try passwords at home. Take a random one of 12 characters
  or more.
- After the share of time is used up the radio is silent for some minutes.

This was tested in a simulation only, **never on the air**.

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

- answer a ping, a data packet, a radio check, a call alert or a question for its
  status,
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

## rtxctl.py tun

The same network through the serial port, on Linux only. It needs `sudo` because
it makes a network interface.

```
sudo scripts/rtxctl.py tun --rx-only
sudo scripts/rtxctl.py tun --group 91
```

- Without `--rx-only` every packet to 10.184.x.y is transmitted.
- `--group 91` also sends packets for 12.0.0.91 to the talkgroup 91.
- `--confirmed` asks for acknowledgements, `--rate` sets the coding.
- The interface is `dmr0`. End it with Ctrl-C.

## M17 speeds

**Settings > M17 > IP Speed** sends packets 1.3 to 5 times faster, or picks the
speed by itself (Auto, needs confirmed packets). **Only this firmware reads
them**, and they were not tried on the air. Leave it at M17 for other radios.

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

## Quick test without a second radio

1. `ping 10.184.255.1` in USB Network: the cable side works.
2. **Packets heard** on a busy data channel: receiving works.
3. A ping to a second station, or a second radio, is the only test of the air
   side. Use an antenna or a dummy load, the lowest power, and a frequency where
   you may send.
