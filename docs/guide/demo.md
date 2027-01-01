<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# The demo

[Back to the guide](README.md)

Small scripts, web pages and samples that show what the radio can do, and are
good to learn from: each one is short and has comments. They were tried in the
emulator and with the network code on a PC, **not yet on a radio**.

**Nothing in the demo transmits by itself.** One script can send, and only after
you allow it and press two keys.

## Install

Connect the radio with the USB cable. In the directory of the repository:

```
scripts/rtxctl.py demo-install
scripts/rtxctl.py demo-settings on
```

- **demo-install** shows the free space, then copies 44 files, 112 KB. On the
  flash they take about 300 KB, as each file uses whole blocks. A file of yours
  is never overwritten: it says "kept your ...". `--dry-run` only tells what it
  would do, `--force` writes over your files too. Run it again after an update.
- **demo-settings on** switches on the web page, forms on it, the pages of the
  radio's state and the chat room, for the USB cable only. It asks for a network
  password if the radio has none. Your own password stays. Anyone at the cable can
  use the chat room without a password.

Without a terminal, give the password in the variable `OPENRTX_PASSWORD`.

## Remove

```
scripts/rtxctl.py demo-remove
```

It stops the scripts, removes the files of the demo that you did not change, and
sets the settings back, also the password if the demo set it. What you changed
yourself in the meantime stays. The logs in `/scripts/log` stay too:
`scripts/rtxctl.py rm /scripts/log/demo-overs.log`. To put only the settings back,
use `demo-settings off`.

## A tour of five minutes

Before: install, charge the battery, set the clock. A second radio on the same
frequency makes minute 1 nicer.

**Minute 1, the radio.** On the main screen, **MONI + 5** goes through the modes. **Menu >
Scope** shows the signals around the frequency; let somebody transmit. Esc,
then **Menu > Fox hunt**: the beep gets higher as the signal gets stronger.

**Minute 2, it can be programmed.** **Menu > Tools > Scripts**. The list is in the order
of the alphabet; Enter starts and stops.

- `demo-tour`: the radio shows itself, 45 seconds.
- `demo-simon`: listen to the tones, repeat them with 1 to 4. Stay in this list.
- `demo-overs`: runs on in the background and notes every signal from now on.

**Minute 3, it has a web page.** Open **Menu > USB Network**. On the PC open
<http://10.184.255.1/>. Show **Live signal** and transmit with the second radio, then
**Status**, a page a script on the radio writes. The user name is free, the
password is the network password.

**Minute 4, the visitors take part.** **Tune** changes the frequency from the
browser: look at the radio. Let somebody write in the **Guest book**, ask the
**Oracle**, and draw in the **Drawing pad**.

**Minute 5, what was noted.** **Logs** has the overs `demo-overs` saw. At the
end of the start page, **SSTV pictures** has the test picture. On the radio **Menu >
Recorder** and `#` plays the tones, and **Menu > Games** has chess.

## What is there

### Scripts, in Tools > Scripts

| Script | What you see and hear |
|---|---|
| `demo-hello` | a greeting, two tones, the light; then the names of five keys you press |
| `demo-simon` | a game: repeat a row of tones that grows. 1 to 4 |
| `demo-quiz` | five questions about radio, 1 is yes, 2 is no |
| `demo-clock` | time and date with seconds, for two minutes |
| `demo-morse` | OPENRTX as Morse in the speaker |
| `demo-meter` | the signal as a bar, and the last nine levels as digits |
| `demo-gps` | position, height, speed, satellites |
| `demo-events` | writes on the screen what happens: keys, signals, messages, calls |
| `demo-record` | records four seconds of your voice and plays them |
| `demo-tour` | themes, modes, scope, fox hunt; then everything as before. If you stop it early, set theme and mode back by hand |
| `demo-battery` | in the background: battery to a log each minute, warns below 10 % |
| `demo-overs` | in the background: time, frequency, length, level and caller of every signal |
| `demo-send-tx` | **(TX)** sends your callsign in Morse. See below |

In the list, `*` starts a script at each power-on, `#` shows its log. On the main
screen digits tune the radio, so stay in the list for the games.

`demo-send-tx` needs your callsign, **Tools > Scripts > Settings > May transmit**, and a
channel from 433.05 to 434.79 MHz (the limits are settings). Start it, press 7, then
9, go to the main screen within ten seconds. Any other key cancels. Switch **May
transmit** off afterwards.

### Pages in the browser

| Page | Made by | What it does |
|---|---|---|
| Live signal | the browser | asks the radio twice a second, values and a graph |
| Channels | the browser | the channel list with search, and where they are in the bands |
| Logs | the browser | table of `demo-overs`, graph of `demo-battery` |
| Status | a script, `status.rtx` | values and bars, new every five seconds, without code in the browser |
| Antenna | a script, `antenna.rtx` | a form: type MHz, get the length |
| Oracle and dice | a script, `oracle.rtx` | an answer to any question |
| Tune | a script, `tune.rtx` | three buttons that change the frequency |
| What is this radio, Keys, Frequency chart | files | to read |
| Fox hunt, Drawing pad | files | a game, and a picture of 160 x 128 to save |
| Text page | file, `air.htm` | 255 bytes for **Tools > Web pages** on a radio |

A script cannot keep what visitors write. The guest book is therefore the message
board of the firmware, `/radio/board`.

With little free memory, for example with another page script running, a script
page says "No memory for the script now" and works again later. The files need no
memory of their own.

### Samples

| File | Use |
|---|---|
| `/msg/quick.txt` | quick texts: Messages > New Message > Quick Text |
| `/config/pace.txt` | a PACE plan: More tools > PACE plan |
| `/config/bookmarks.txt` | a bookmark for Tools > Web pages |
| `/sstv/00000_demo.bmp` | test picture: Messages > SSTV > Send Picture. **(TX)** Enter twice sends it |
| `/rec/demo_tones.wav` | three seconds of tones for the recorder |
| `/demo/` | waypoints, repeaters, schedules, channels, a one-time code. **Not in use** until you copy them, see `/demo/README.txt` |

If you had one of these files already, yours is kept. Importing
`/demo/channels.csv` deletes the channels you have: make a
[backup](rtxctl.md#care-and-repair) first.

## Each feature and its demo

Go to the entry named in [All features](features.md) for where it is.

- **Alone**: you can show it with one radio. The PC with the USB cable counts as
  part of the radio.
- **Second**: another station is needed, and what it has to be. Most of these
  transmit: use a free frequency you may use, and low power.
- **None**: there is no demo, and why.

"Own radio" is a second radio with this firmware. The emulator cannot be the second
station: it has no antenna. To see a screen without a radio it is enough, see
[For developers](developer.md).

Of 204 features 83 can be shown alone, 110 with a second station, 11 have no demo.

### FM and tones

| Feature | Demo | How |
|---|---|---|
| FM voice | Second | any FM radio: talk to each other. MONI + 4 changes the bandwidth |
| Squelch in dBm | Alone | MONI + Up or Down until the noise starts; Live signal in the browser shows the level |
| Auto squelch | Alone | on a free frequency hold MONI + 7: it sets itself just above the noise |
| Noise squelch | Alone | change Sql type and tune to a weak signal |
| CTCSS, DCS | Second | an FM radio with the same tone is heard, without it not |
| Tone search | Second | an FM radio that sends a tone: the tone appears |
| Tone tail | Second | an FM radio with a tone: compare the end of an over with Off, On and 180 degrees |
| Roger beep | Second | any FM radio: hears the beep at your end |
| 1750 Hz tone burst | Second | any FM radio: hears it with PTT + `#` |
| DTMF text | Second | any FM radio: hears the tones; an own radio shows the digits |
| 5-tone call | Second | own radio with Selcall on: shows the ID |
| DTMF reception | Second | any radio with DTMF keys |
| Code squelch | Second | any radio with DTMF keys: silent until the code comes |
| DTMF keys | Second | any FM radio: hears the digits you press |
| 5-tone IDs | Second | own radio or one with 5-tone |
| MDC1200 IDs | Second | own radio or one with MDC1200 |
| MDC1200 emergency | **None** | an alarm is nothing to play with; a radio with MDC1200 and a dummy load |
| FleetSync IDs | Second | a radio with FleetSync |
| Busy channel | Second | any FM radio: while it sends, your PTT is refused |
| VOX | Second | any FM radio: hears you without the PTT |
| Microphone compressor | Second | any FM radio: whisper and shout with Off and Strong |
| USB sound card | Alone | switch it on, record from the sound card on the PC with the squelch open |
| PC audio on the air | Second | any FM radio: hears the music of the PC |
| Repeater shift | Alone | MONI + 0 on a repeater frequency: the shift stands on the screen. To use it, a repeater |
| DIRECT, REVERSE | Alone | on a channel with a shift press MONI + 0 and look at the frequency |
| Equalizer and tone filter | Second | a radio that sends voice: change Audio low and high meanwhile |

### DMR

| Feature | Demo | How |
|---|---|---|
| DMR voice | Second | any DMR radio, same colour code, timeslot and talkgroup |
| DMR2 voice | Second | own radio in DMR2 |
| Timeslot, colour code | Alone | MONI + 1, 2, 3 in the mode DMR: the values change on the screen |
| Use of a repeater | Second | a DMR repeater; never tried |
| Type a target | Alone | Tools > DMR call, type a number: it is the new target |
| Timeslot of a contact | Alone | give a contact a timeslot, call it: the slot on the screen changes |
| Private calls, reply time | Second | any DMR radio calls your ID, press PTT within the time |
| Busy channel | Second | any DMR radio in a call: your PTT is refused |
| Call tones | Second | any DMR radio: tones at the start and end of its call |
| Talkgroup filter, listen all | Second | any DMR radio on another talkgroup |
| Names of callers | Second | any DMR radio, and a user list on yours |
| Talker alias | Second | any DMR radio that shows or sends it |
| Call alert, radio check | Second | any DMR radio: rings, answers |
| Emergency call | **None** | an alarm is nothing to play with. Only into a dummy load, with an own radio beside it |
| Colour code finder | Second | any DMR radio: its colour code appears |
| Roaming | **None** | needs two repeaters with an overlap |
| Position in a call | Second | own radio, GPS outdoors |
| Position report | Second | own radio, GPS outdoors |
| Voice level | Second | DMR radios with a loud and a soft talker |
| Confirmed data | Second | own radio: sends a DMR text, yours answers |
| Preamble | **None** | nothing to see: it is a longer start of a message |

### M17 (mod)

| Feature | Demo | How |
|---|---|---|
| M17 voice | Second | own radio, or any M17 station |
| Destination | Alone | `#` on the main screen in M17, type a callsign: it stands on the screen |
| Reflector commands | Second | an M17 repeater with a link to the internet |
| Channel access number | Second | own radio with another number: not heard |
| Text with the voice | Second | own radio: shows it while you talk |
| BERT | Second | own radio sends BERT: the errors are counted |
| Busy wait | Second | any radio on the channel: the text leaves after its over |
| Packets | Second | own radio: Tools > Ping |
| Confirmed packets | Second | own radio, and a PC at each |
| Fast packets | Second | own radio, both with the same IP Speed |

### System Fusion (mod)

| Feature | Demo | How |
|---|---|---|
| Voice in DN mode | Second | a System Fusion radio in DN, or an own radio |
| Group number DG-ID | Second | the same with another DG-ID: not heard |

### APRS and packet

| Feature | Demo | How |
|---|---|---|
| Position | Second | to receive: 144.800 MHz near a road or town. To send: an APRS receiver |
| Messages | Second | own radio or any APRS station with messages |
| Station list | Second | leave the radio on 144.800 MHz, open Menu > APRS and the page APRS stations |
| Error correction | Second | own radio, or a PC with a program that reads FX.25 |
| Beacons | Second | an APRS receiver. It sends by itself: switch it off after |
| Beacons from other modes | Second | the same, while you stay in FM |
| What a position holds | Second | an APRS receiver that shows symbol, course and speed |
| Acknowledge | Second | own radio: its message is marked as received |
| Digipeater | Second | two APRS stations |
| iGate, receive only | Second | `scripts/rtxctl_igate.py --aprs` without more: prints what it would send |
| KISS | Alone | start an APRS program on the PC with `rtxctl kiss`: it shows what is received on 144.800 MHz |

### Text and paging

| Feature | Demo | How |
|---|---|---|
| POCSAG | Second | own radio in POCSAG or a pager |
| Pager list, saved pages | Second | the same: the pages stand on Pager messages in the browser |
| RTTY | Second | own radio in RTTY, or a PC that hears an FM radio |
| CW, sending | Second | any FM radio: hears the Morse of `demo-send-tx` |
| CW, receiving | Second | own radio that sends CW as a tone: letters appear |
| Hell | Second | a PC with a Hell program that hears an FM radio |

### SSTV and pictures

| Feature | Demo | How |
|---|---|---|
| Send, Robot 36 | Second | own radio in the mode SSTV, or a phone with an SSTV app beside an FM radio. Send `00000_demo.bmp` |
| Send, Martin M1 and M2, Scottie S1 and S2, Robot 72, Wraase SC2-180, PD50, PD90, PD120 | Second | the same; set SSTV TX |
| Send, PD160, PD180, PD240, PD290 | Second | the same; up to five minutes for a picture |
| Receive | Second | a phone with an SSTV app that plays into an FM radio, or an own radio |
| Save pictures | Second | the same with SSTV Save on; then SSTV pictures in the browser |
| Picture of the screen | Alone | MONI + F1, then Menu > Files > screens, or `rtxctl screenshot a.png` |

### OOK and decoders

| Feature | Demo | How |
|---|---|---|
| Send remote codes | Second | a 433 MHz switch or an own radio with `rtxctl ook list` |
| Receive remotes (mod) | Second | a remote for 433.92 MHz: press it in the mode OOK, look at Sensors, remotes in the browser |
| Receive sensors (mod) | Second | a wireless thermometer for 433.92 MHz. Wait some minutes |
| Record a signal (mod) | Second | a remote for 433.92 MHz: `rtxctl ook capture` |
| Weather balloons (mod) | Second | a weather balloon in range, mostly after noon and midnight UTC |
| Weather warnings (USA) | Second | the weekly test of a NOAA station |
| Warnings by county, with sound | Second | the same with a county that is not in the test, then with one that is |

### Scanning and scope

| Feature | Demo | How |
|---|---|---|
| Scan | Alone | `*` on the main screen. It stops where a signal is |
| Scan lists, leave out | Alone | `*` on a channel in the list, then scan: it is left out |
| Priority channel | Second | any FM radio on the priority channel while you scan |
| Sides A and B | Alone | MONI + `*`: two frequencies in turns |
| Dual watch | Second | any FM radio on the other side |
| Full watch | Second | `rtxctl scan list 1 1 2 3`, DW list 1, dual watch on; any FM radio on one of the channels |
| Zone by position | Alone | set a fixed position, in Zone places press Enter on a zone, set Zone by place to Ask: on the main screen the question comes within 15 seconds |
| Band scope | Alone | Menu > Scope, or `demo-tour`. Any transmitter shows as a peak |
| Auto listen | Second | any FM radio within the scope |
| Fox hunt | Alone | Menu > Fox hunt, or `demo-tour`; better with a hidden transmitter. The same as a game: Fox hunt in the browser |
| Fox hunt: history | Alone | `*` in Fox hunt, then walk around a transmitter |

### Networking and services

| Feature | Demo | How |
|---|---|---|
| USB Network | Alone | minute 3 of the tour |
| Web page | Alone | minute 3 of the tour |
| Chat and board for guests | Alone | Guest book and chat room in the browser |
| Pages of what was heard | Alone | the links at the end of the start page. They fill when something was heard |
| Pages by scripts | Alone | Status, Antenna, Oracle, Tune |
| Test services | Alone | set Services to Page, test, then `nc 10.184.255.1 13` tells the time |
| Command line, chat room | Alone | `telnet 10.184.255.1 87` from two windows: a chat |
| Read-only password | Alone | set USB Network > Read password, open the web page with it: forms ask for the other one |
| Browser | Alone | Tools > Web pages, Bookmarks, Demo page: it comes from the own flash |
| Terminal, IRC | Alone | Tools > Terminal, Kind: Own chat, with somebody in the chat room in the browser. IRC needs a server on the PC |
| List of addresses | Alone | Tools > All addresses, or `rtxctl net` |
| Own addresses, name search | Alone | the Network settings; the list of addresses shows the change |
| Ping by M17 (mod) | Second | own radio with Answer pings |
| Ping by DMR | Second | own radio with Answer pings; never worked on the air yet |
| Packets heard | Second | own radio that pings |
| PC network by radio | Second | own radio, and a PC at each |
| Web page by radio | **None** | does not work well yet, see [Limits](limits.md) |
| Radio control by radio | Second | own radio; slow |
| PC and radio together | Second | own radio, and a PC at yours |
| Connections by radio | Second | own radio, and a PC at each |
| Status by radio: Status | Second | own radio that answers |
| Status by radio: All | Second | own radio that answers |

### Automation and scripts

| Feature | Demo | How |
|---|---|---|
| Scripts on the radio | Alone | all `demo-` scripts |
| Start at power-on | Alone | `*` on `demo-clock`, At power-on in the settings of Scripts, then switch off and on |
| [Demo](demo.md) | Alone | this page |
| Scripts that transmit | Second | any FM radio hears `demo-send-tx` |
| Files, pictures, data in scripts | Second | start `received.rtx` from `scripts/examples/automation`, send a file from an own radio |
| Command files | Alone | `rtxctl run scripts/demo/show.txt`: the PC leads the radio through frequencies and the scope, and takes a picture of the screen |
| Settings profiles | Alone | More tools > Profiles, `*` saves one; change Brightness and VOX, then Enter on it: VOX is marked `!`, Enter leaves it alone |
| Schedules | Alone | copy `/demo/schedule.txt`, change a time to the next minute |
| Parrot | Second | any FM radio: hears its own over again. Switch it off after |
| Text gateway | Second | own radio and a pager or a third radio |

### Messages and encryption

| Feature | Demo | How |
|---|---|---|
| DMR texts | Second | own radio, or a DMR radio with the same format |
| M17 texts (mod) | Second | own radio |
| Inbox, contacts, quick texts | Alone | Messages > New Message > Quick Text has the texts of the demo; do not press Send Now |
| Calmer message screens | Alone | Messages > New Message has six entries; Messages > Settings > Mode list and Inbox rows bring the old look |
| Confirmation and repeats | Second | own radio, switched off at first |
| Encrypted texts, M17 (mod) | Second | own radio with the same key, and a third that sees only signs |
| Encrypted texts, DMR | Second | the same |
| Mesh (mod) | **None** | needs three radios, two of them out of reach of each other |
| Mesh text to a callsign | Alone | Messages > New Message > Mesh, `#`, type a callsign of your contacts, Enter: its ID appears |

### Storage and files

| Feature | Demo | How |
|---|---|---|
| File system | Alone | Menu > Files: look into `www/demo` and open `demo/README.txt` |
| USB Files | Alone | open it: the radio appears in the file manager of the PC |
| Files over the serial port | Alone | `rtxctl ls /www/demo`, `rtxctl get /sstv/00000_demo.bmp` |
| File work beside USB Files | **None** | nothing to see: things that used to wait do not |
| Settings as text | Alone | `rtxctl config get` |
| Codeplug as tables | Alone | `rtxctl config export`, then open `/config/channels.csv` |
| Codeplug editor | Alone | F1 on a channel in the list |
| Save what is tuned | Alone | MONI + Enter, a name, Save |
| Channel by number | Alone | type a number on the screen of the channels; needs channels |
| Find by name | Alone | `0` in the channel list, type a part of a name |
| Recorder | Alone | `demo-record`, or play `demo_tones.wav` with `#` |
| Record System Fusion | Second | a YSF channel, Enter in the recorder, a call of another Fusion radio in DN |
| Auto record | Second | any FM radio: each over is a file |
| Send a recording | Second | any FM radio: hears `demo_tones.wav` with 5 in the recorder |
| Record your own FM | Second | any FM radio, to hear how you sound |
| File transfer | Second | own radio: send `/demo/README.txt` |
| Going on after a break | Second | send `/screens` or another folder with a picture, switch the receiver off in the middle and on again, send the folder once more |
| Files to a group | Second | two or more own radios |
| Share a zone | Alone | Zone to file, delete the zone, Import zone. Over the air with an own radio |
| Event log, Last heard | Second | any radio: its over is in the list, and in Logs with `demo-overs` |
| Over reports | Second | any FM radio: talk 5 s from here, then from the next room, and compare the lines; then More tools > Over reports |
| Answer a station heard | Second | any DMR or M17 radio: Enter in Last heard |

### PC tools and companion app

| Feature | Demo | How |
|---|---|---|
| Control over USB | Alone | `rtxctl freq 433.500`, `rtxctl key f1`: the radio follows |
| PTT of the PC | Second | any FM radio: `rtxctl ptt 2` |
| Backup and restore | Alone | `rtxctl backup my-backup`; it takes some minutes. Do not show the restore |
| Screen and keys in a window | Alone | `rtxctl emulate` |
| Companion app | Alone | `rtxctl serve` |
| rigctld | Alone | start `scripts/rtxctl_rigctld.py`, connect a Hamlib program |
| Fault reports | Alone | Tools > Diagnostics |
| Crash in the event log | **None** | needs a crash; it then stands in the log as CRASH |
| Bootloader | **None** | the radio only goes dark, and it is for updates |

### Emergency tools

| Feature | Demo | How |
|---|---|---|
| PACE plan | Alone | More tools > PACE plan: Enter shows the note, again tunes |
| Net control | Alone | `*`, type some callsigns, Enter changes the state |
| Quiet stations of a net | Alone | set Quiet stations to 5 min, check two callsigns in, press `1` on one after 5 minutes: the other one is quiet, `3` goes to it |
| APRS emergency | **None** | it would send an alarm to everyone |
| Lone worker timer | Alone | leave Alarm at Siren only, set 5 min and wait. Any key answers, Enter ends the siren |

### Display and controls

| Feature | Demo | How |
|---|---|---|
| Home screen: Frequency | Alone | change Home screen and go back |
| Home screen: Channel, boot screen | Alone | the same; the boot screen at the next power-on |
| Themes, colours | Alone | `demo-tour`, or the setting |
| Night theme | Alone | Night theme on: By the clock, Night from: the hour it is now. Set it back |
| Boot picture | Alone | `rtxctl put picture.bmp /config/boot.bmp`, Boot screen: Picture, then switch off and on |
| MONI macros | Alone | MONI + 5 and MONI + 6 on the main screen |
| F1 | Alone | press it on the main screen |
| Other actions of F1 | Alone | choose another one, press F1 |
| Digit shortcuts | Alone | `rtxctl shortcut set 1 menu Scope`, then hold `1` on the main screen |
| Help on a setting | Alone | hold `#` on any setting |
| Help on every menu entry | Alone | hold `#` in the main menu, in Tools or in Games |
| Voice prompts, reading aloud | Alone | needs the voice files, `rtxctl voice`; then turn Voice on and walk through the menu |
| Volume lock | Alone | switch it on and turn the knob |
| Finer volume | Alone | open the squelch, turn the knob slowly over the whole turn: it must get louder all the way; then Volume steps 0.5 dB and the same again |

### Power, standby and transmitting

| Feature | Demo | How |
|---|---|---|
| Power in watts | Alone | MONI + 6 shows the steps. To measure them, a power meter |
| Power below 50 mW | Second | a receiver that shows the level |
| Transmit timer | Second | a dummy load: set 30 s and hold the PTT |
| PTT toggle | Second | any FM radio, or a dummy load |
| PTT in menus | Second | any FM radio, or a dummy load |
| TX without PTT: Any screen | Second | own radio that asks for the status while you are in a menu |
| TX without PTT: Also when dark | Second | the same in standby |
| Frequency trim | **None** | needs a frequency counter |
| On with the knob off | Alone | switch it on, turn the knob off: dark, but `rtxctl status` answers |
| Dark with the knob on | Second | own radio: asks for the status, the dark one answers |
| Battery save | **None** | nothing to see but a longer life of the battery; `demo-battery` notes it |
| Battery beep, battery trim | **None** | needs an empty battery, or a voltmeter |
| Battery time left, history | Alone | More tools > Battery, after 20 minutes on the battery |
| Safe power-on | Alone | set it to Both, switch off and on: the seconds left are in the top bar |
| Power off when idle | Alone | set 10 min and wait: it warns one minute before |

### Security

| Feature | Demo | How |
|---|---|---|
| PIN at power-on | Alone | set one, switch off and on. Write it down first |
| Key lock, PTT lock | Alone | MONI + 9, press keys, MONI + 9 |
| Dark LEDs and screen | Alone | switch it on; the screen stays dark until you press a key |
| Network password | Alone | the browser asks for it at Status. Use it, or see the page refuse |

### Games and tools

| Feature | Demo | How |
|---|---|---|
| Chess against the radio | Alone | Menu > Games > Chess |
| Seven other games | Alone | Menu > Games |
| Games between radios | Second | own radio with Radio games on; each move transmits |
| GPS position, trip, waypoints | Alone | `demo-gps` outdoors. Copy `/demo/waypoints.csv`, then GPS, 2 |
| Another name for a waypoint | Alone | GPS, 2, then `*` on a waypoint, type, Enter |
| Nearest repeaters | Alone | copy `/demo/repeaters.csv`, then GPS, 4. Without a fix use Fixed position |
| Satellites in view | Alone | outdoors: GPS, 5. Enter shows the signals |
| Track log, signal log | Alone | switch it on, take a walk, open the file in a map program |
| Calculator, ciphers, RF, units | Alone | Menu > Tools; compare RF calculations with Antenna in the browser |
| Satellites | Alone | needs a file of elements from the internet, see [Satellites](more-tools.md#satellites). They are old after two weeks, so the demo has none |
| Radar | Second | some APRS stations on 144.800 MHz, and your position |
| Locator, sun, fixed position | Alone | type 51.4779 and -0.0015 as Fixed position, open Locator: Greenwich, IO91XL |
| Converter | Alone | set an offset of -125 on 139.200 MHz: 14.200 stands on the screen. Set it back |
| Missed calls | Second | any DMR radio calls your ID, wait a minute |
| Morse trainer | Alone | More tools > Morse trainer |
| One-time codes | Alone | copy `/demo/otp.txt` to `/otp/keys.txt`: the code of the published test key |
| QR code | Alone | More tools > QR code, read it with a phone. Right shows the next one |
| Audio spectrum | Alone | in FM with squelch 0: the noise. With a second radio, whistle into it |

### Not built

What is [not built](features.md#not-built) has no demo either.
