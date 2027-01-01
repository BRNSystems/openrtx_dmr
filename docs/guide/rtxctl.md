<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# rtxctl.py, the PC tool

[Back to the guide](README.md)

`scripts/rtxctl.py` controls the radio over the USB cable. It needs Python 3.
Start it in the directory of the repository.

```
scripts/rtxctl.py status
```

- It finds the radio by its name on USB, or takes the emulator if that is running.
  Choose another port with `-p PORT`, or `-p udp` for a radio in
  [USB Network](networking.md#usb-network). The option comes **before** the
  command.
- `--log`, also before the command, prints the radio's debug text.
- `scripts/rtxctl.py COMMAND --help` explains each command.
- While **USB Files** is open on the radio, the tool cannot reach it.

**(TX)** below marks commands that transmit. They need a channel on which you may
send.

## See what the radio does

| Command | Purpose |
|---|---|
| `rtxctl.py ping` | is it there |
| `rtxctl.py net` | [all addresses](networking.md#who-is-reached-how) of the radio and the PC, and what answers where |
| `rtxctl.py status` | frequency, mode, signal, squelch, power, DMR |
| `rtxctl.py screenshot screen.png` | picture of the screen |
| `rtxctl.py memory` | free memory |
| `rtxctl.py stacks` | reserves of the firmware's threads |
| `rtxctl.py crash` | the last crash |
| `rtxctl.py log --previous` | text log |
| `rtxctl.py console --events` | debug text as it comes, with messages |
| `rtxctl.py c6000 status` | the digital modem |

## Tune and operate

| Command | Purpose |
|---|---|
| `rtxctl.py freq 433.500` | same frequency for RX and TX, in MHz |
| `rtxctl.py freq 145.600 145.000` | RX and TX |
| `rtxctl.py mode dmr` | aprs cw dmr dmr2 dstar fm m17 nxdn ook p25 pocsag rtty sonde sstv ysf |
| `rtxctl.py bandwidth 12.5` | FM bandwidth |
| `rtxctl.py power 1000` | in mW |
| `rtxctl.py squelch -110` | in dBm |
| `rtxctl.py channel 5` | memory channel |
| `rtxctl.py save-channel "My repeater" --zone` | what is tuned as a new channel; without a name the radio proposes one; `--zone`: also into the zone in use |
| `rtxctl.py dmr --cc 1 --ts 2` | colour code, timeslot |
| `rtxctl.py dmr-call 1234567 --private` | whom PTT calls; nothing: the channel's contact |
| `rtxctl.py shift set --direction minus` | repeater shift; `shift settings` for region and automatic shift |
| `rtxctl.py key esc 1 4 5 5 0 0 0` | press keys |
| `rtxctl.py key f1 --long` | long press |
| `rtxctl.py ptt 5` | (TX) hold the PTT for 5 s |

`key` knows: 0 to 9, star, hash, enter, esc, up, down, left, right, moni, f1 to f6,
volup, voldown.

## Scan, dual watch, scope, fox hunt

| Command | Purpose |
|---|---|
| `rtxctl.py scan start mem` | scan the channels, `vfo` for frequencies |
| `rtxctl.py scan stop` | |
| `rtxctl.py scan delete` | leave the present channel out of this scan |
| `rtxctl.py scan skip 7 on` | leave channel 7 out |
| `rtxctl.py scan list 1 3 4 5` | scan list 1 holds channels 3, 4 and 5 |
| `rtxctl.py scan priority 1 --interval 3` | priority channel |
| `rtxctl.py scan watch` | print what it finds |
| `rtxctl.py dual on` | dual watch |
| `rtxctl.py dual set --quiet 3` | its times |
| `rtxctl.py scope start 433.5` | open the scope |
| `rtxctl.py scope watch` | print the sweeps |
| `rtxctl.py fox start` | open the fox hunt |
| `rtxctl.py sonde --watch` | print the weather balloons heard, in the mode SONDE |
| `rtxctl.py ook list --watch` | print the remotes and sensors heard, in the mode OOK |
| `rtxctl.py ook status` | noise and carrier as the receiver sees them |
| `rtxctl.py ook capture a.wav --seconds 10` | store what the receiver hears, 24 kHz |
| `rtxctl.py ook times a.txt` | store the on and off times |

## Messages

All of these transmit (TX).

| Command | Purpose |
|---|---|
| `rtxctl.py sms 1234567 "Hello"` | DMR text |
| `rtxctl.py sms 1234567 "Hello" -f etsi` | tms standard etsi hytera defined |
| `rtxctl.py m17 ALL "Hello"` | M17 text |
| `rtxctl.py mesh 16777215 "Hello"` | mesh over M17, to everybody, a DMR ID or a callsign |
| `rtxctl.py aprs N0CALL-7 "Hello"` | APRS message |
| `rtxctl.py pocsag 1000 "Hello"` | page |
| `rtxctl.py rtty 16777215 "Hello"` | RTTY to everybody |
| `rtxctl.py cw "CQ TEST"` | also `hell`, `dtmf` |
| `rtxctl.py sstv-send --file picture.png` | picture |

`rtxctl.py monitor` prints received messages and packets, without transmitting.

## Files

| Command | Purpose |
|---|---|
| `rtxctl.py ls /rec` | list |
| `rtxctl.py get /config/settings.ini` | copy to the PC |
| `rtxctl.py put quick.txt /msg/` | copy to the radio |
| `rtxctl.py rm /rec/old.wav` | delete, `-r` for a directory |
| `rtxctl.py mkdir /test` | |
| `rtxctl.py df` | free space |
| `rtxctl.py demo-install` | scripts, web pages and samples, see [The demo](demo.md) |
| `rtxctl.py demo-settings on` | switch on what its web pages need, `off`: back |
| `rtxctl.py demo-remove` | take the demo away |
| `rtxctl.py voice` | load the voice files |
| `rtxctl.py sstv-list` | received pictures |
| `rtxctl.py sstv-save picture.png --saved latest` | copy one |
| `rtxctl.py sstv-settings --save on --keep 20` | |
| `rtxctl.py sstv-status` | the reception in progress; `sstv-delete` removes pictures |

## Settings and codeplug

| Command | Purpose |
|---|---|
| `rtxctl.py config get` | print all settings |
| `rtxctl.py config set scan_hang_100ms=30` | change one or more |
| `rtxctl.py config pull my-settings.ini` | copy all to the PC |
| `rtxctl.py config push my-settings.ini` | and back |
| `rtxctl.py config export` | write the codeplug to CSV files on the radio |
| `rtxctl.py config import channels zones` | read them |
| `rtxctl.py profile save hike` | the present settings under a name; `list`, `rm` |
| `rtxctl.py profile diff hike` | what switching to it would change |
| `rtxctl.py profile load hike` | switch to it; `--all` also what is marked `!` |
| `rtxctl.py shortcut set 1 menu Scope` | what a digit runs; `list`, `clear 1` |
| `rtxctl.py zone-place set Town 48.15 17.11 20` | place and radius (km) of a zone; `list`, `rm Town` |
| `rtxctl.py userdb-import user.csv --prefix 232` | DMR user list; `userdb-build` only writes the file |
| `rtxctl.py zone-export 1` | a zone as a file to share |
| `rtxctl.py zone-import /inbox/Zone.zone.csv` | |

The names of the settings are in the [reference](settings.md). While the radio
transmits, nothing is changed: `set`, `push`, `reload` and `import` wait up to a
minute for the end.

## Recorder and event log

| Command | Purpose |
|---|---|
| `rtxctl.py rec start --mic` | memo; without `--mic` the radio |
| `rtxctl.py rec stop` | |
| `rtxctl.py rec ls` | |
| `rtxctl.py rec play memo.wav` | on the radio |
| `rtxctl.py rec send memo.wav` | (TX) |
| `rtxctl.py events read --count 20` | log of the overs |
| `rtxctl.py events heard` | last callers |
| `rtxctl.py net-control` | the stations of a net, and who went quiet |

## Scripts

| Command | Purpose |
|---|---|
| `rtxctl.py script put msglog.rtx` | load and check |
| `rtxctl.py script run msglog.rtx` | load, start and show the output |
| `rtxctl.py script ls` | |
| `rtxctl.py script start msglog` | also `stop`, `check`, `rm` |
| `rtxctl.py script log msglog` | |
| `rtxctl.py script autostart msglog on` | at power-on |
| `rtxctl.py script clear` | allow the start after a crash |
| `rtxctl.py run commands.txt` | command file that runs on the PC |

See [Scripts](scripts.md).

## Data and network

| Command | Purpose |
|---|---|
| `sudo rtxctl.py tun` | (TX) IP network over the air |
| `sudo rtxctl.py tun --rx-only` | only listen |
| `rtxctl.py send-data 1234567 --file packet.bin --confirmed` | (TX) one data packet, for tests |
| `rtxctl.py file-send 1234567 list.txt` | (TX) file of the PC to a radio, DMR |
| `rtxctl.py file-recv --out .` | (TX) receive files on the PC; it answers |
| `rtxctl.py xfer-send 1234567 /share/Zone.zone.csv --wait` | (TX) file of the radio |
| `rtxctl.py xfer-send 91 /share/Zone.zone.csv --group` | (TX) to a talkgroup |
| `rtxctl.py xfer-status` | how far it is; `xfer-cancel` ends it |
| `rtxctl.py nc 1234567 23 --shell` | (TX) command line of another radio, [by radio](networking.md#the-radio-as-a-client) |
| `rtxctl.py -p udp nc 10.184.255.1 23 --shell` | command line of your own radio, over USB Network |
| `rtxctl.py kiss --aprs` | modem for APRS programs |
| `rtxctl.py mmdvm --mode ysf` | (TX) [modem of a hotspot program](networking.md#hotspot), System Fusion or D-STAR |
| `rtxctl_igate.py` | received APRS packets to the internet, [one way](data-modes.md#igate-what-the-radio-hears-on-the-internet) |
| `rtxctl.py spy` | raw digital frames, for developers |

See [Networking](networking.md).

## M17

| Command | Purpose |
|---|---|
| `rtxctl.py m17x dest N0CALL` | destination |
| `rtxctl.py m17x link --reflector M17-USA --module A` | link a reflector |
| `rtxctl.py m17x bert --mode rx` | bit error test, `--mode tx` transmits |

`link`, `unlink`, `info` and `echo` go out with the next PTT, or at once with
`--when now` (TX).

## Audio and control from a window

| Command | Purpose |
|---|---|
| `rtxctl.py emulate` | the radio's screen and keys in a window |
| `rtxctl.py serve --open` | companion app in the browser |
| `rtxctl.py audio-rx` | received digital voice to the standard output, 8 kHz, 16 bit |
| `rtxctl.py audio-tx` | (TX) the same from the standard input, in DMR or DMR2 |

The companion app has a page for messages, codeplug tables, what was heard,
the band scope, pictures, recordings, scripts, satellites, files, settings and
backup. Transmitting is behind the switch "Allow transmit", and the page shows
first what goes out. `rtxctl.py -p udp serve` uses the USB network. It is only
reachable from this PC. Do not use `--host` to open it to a network: it has no
password.

## Care and repair

These change or erase things. Read [Installing](installing.md) first.

| Command | Purpose |
|---|---|
| `rtxctl.py backup my-backup --verify` | copy of all memory areas |
| `rtxctl.py restore my-backup "External flash" --yes` | write one back |
| `rtxctl.py migrate --backup my-backup --yes` | first conversion, **erases the flash** |
| `rtxctl.py fs-format --yes` | **erases all files** |
| `rtxctl.py export-codeplug my-codeplug` | codeplug of a radio not converted yet |
| `rtxctl.py nvm` | the memory areas |
| `rtxctl.py rssi-cal --measure -80` | correct the meter with a signal generator |
| `rtxctl.py dfu` | start the bootloader |

## Control from other programs (rigctld)

Loggers, satellite trackers and digital mode programs that know Hamlib control a
radio through `rigctld`. This program takes its place:

```
scripts/rtxctl_rigctld.py
```

In the program choose **Hamlib NET rigctl** (model 2), address `127.0.0.1`,
port 4532. `rigctl -m 2 f m l STRENGTH` tries it by hand.

- Frequency, mode, FM bandwidth, sides A and B, split, signal and squelch work.
  Modes are `FM` and `PKTFM`; `PKTFM` is any mode of the radio other than FM.
- A program that sets the frequency without asking for split also sets the TX
  frequency: a repeater shift is lost.
- **PTT is refused.** `--allow-ptt` lets the programs transmit (TX), for 180 s at
  most, or what `--tx-limit` says. TX disabled, the busy channel lock and the
  other locks of the radio stay in force.
- With a [converter](more-tools.md#converter) the programs see the frequency the
  radio shows. Do not set an offset in the program too.
- Only programs on this PC can connect. `--listen 0.0.0.0:4532` opens it to the
  network, where **anybody can control the radio**: there is no password.
- `-p PORT` and `-p udp` choose the radio, as with `rtxctl.py`. Nothing else can
  use the serial port meanwhile.
