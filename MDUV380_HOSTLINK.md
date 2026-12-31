<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# MD-UV3x0: DMR2, DMR Messaging and the Host Link

This document covers the features added to the MD-UV3x0 branch on
2026-11-17: what was added and where, a tutorial, the host link reference, and
channel programming.

1. [What was added](#1-what-was-added)
2. [Tutorial](#2-tutorial)
3. [Host link reference](#3-host-link-reference)
4. [Channel programming](#4-channel-programming)
5. [Status and limits](#5-status-and-limits)

**Status in one line:** everything builds for the MD-UV380 and MD-UV380
Plus, the protocol and framing code passes unit tests, and the host link is
tested end to end against the Linux emulator. Nothing that touches the DMR
radio path (DMR2 voice, DMR messages and data, spy, digital audio) has been
tried on a radio yet. See [Status and limits](#5-status-and-limits).

---

## 1. What was added

### 1.1 DMR2: DMR with Codec2 voice

DMR2 is a separate operating mode (`OPMODE_DMR2`). DMR itself is unchanged
and stays standard AMBE+2 DMR.

- **One DMR implementation, two vocoders.** `OpMode_DMR2` derives from
  `OpMode_DMR` and only passes it another vocoder and feature set ID. The
  HR_C6000 link layer, timing, RF setup and channel settings are shared.
- **Pluggable vocoder.** The DMR codec thread (`core/dmr_codec.c`, formerly
  `ambe_codec.c`) drives any `struct vocoder_ops` (`core/vocoder.h`): AMBE+2
  (`platform/drivers/audio/ambe_open.cpp`) or Codec2 (`core/codec2_dmr.c`).
- **Voice frames.** A DMR voice frame is 72 bits per 20 ms. DMR2 puts the 64
  bits of a Codec2 3200 frame (the M17 codec) in it, followed by a
  CRC-8/I-432-1 (`crc_itu8()`). Frames failing the CRC (AMBE+2 frames, bit
  errors) are played as silence. There is no FEC on the Codec2 bits.
- **The DMR2 flag.** The link control of a DMR2 call carries feature set ID
  **0x4F** (`CODEC2_DMR_FID`) instead of 0x00. The call stays a normal group
  or private voice call for repeaters and networks. DMR2 plays only 0x4F
  calls; DMR mutes them. MMDVMHost (hotspots) regenerates AMBE+2 FEC only for
  FID 0x00 and 0x10, so it passes DMR2 frames untouched. 0x4F is not a known
  manufacturer FID, but it is not allocated by the DMR Association either.
- **UI.** Macro Menu key 5 cycles … → DMR → DMR2 → FM; the channel editor
  offers FM, DMR, DMR2; the main screen shows `DMR2 TG… TS… CC…`; voice
  prompts say "DMR2". DMR ↔ DMR2 keeps the timeslot, colour code and contact.
- **Codeplug.** The TYT channel record stores the mode in 2 bits (1 analog,
  2 digital). DMR2 channels are stored as **3**, a value the TYT firmware does
  not use; the stock CPS and firmware may not show them.

### 1.2 DMR text messages and packet data

- **Packet data** (`protocols/data/dmr_data.c`): unconfirmed data packets
  (ETSI TS 102 361-1 9.2.6) of any service access point (SAP), up to 500
  bytes: a data header with CRC-CCITT, rate 1/2 blocks, a CRC-32
  (`crc_dmr32()`). Checked against captured traffic from ok-dmrlib.
- **Text messages** (`protocols/data/dmr_sms.c`): the Motorola Text Messaging
  Service, the format BrandMeister and most DMR radios use: UDP port 4007 in
  IPv4, radio N at 12.N, UTF-16LE text, up to 64 characters. Received
  messages are acked when the sender asks, and repeats are dropped.
- **Other message formats** (`protocols/data/dmr_sms.c`): received in
  any of them, sent in the one of the transport. DMR Standard as AnyTone
  radios send it (UDP port 5016, CR LF then UTF-16LE), ETSI IP text (port
  5016, UTF-16BE), Hytera as AnyTone radios send it in H-SMS mode, and ETSI
  defined short data text (`DD_HEAD`, sent ISO 8859-1). Only TMS has acks
  and repeat detection. Messenger transports: DMR (TMS), DMR Standard, DMR
  ETSI, DMR Hytera, DMR Defined; `rtxctl.py sms --format`.
- **Position reports** (`protocols/data/dmr_lrrp.c`): Motorola LRRP
  location reports, UDP port 4001. Messages → DMR: Send Position sends the
  GPS fix to BrandMeister's APRS gateway for the own DMR ID (MCC999, MCC
  being its first three digits), which forwards it to APRS-IS. Received
  reports go to the inbox as text, `50.89154N 15.21016E 4km/h 324deg`.
- **Link layer** (`dmr_UV3x0.cpp`): sends and receives data header (type 6)
  and rate 1/2 (type 7) bursts the way it sends the voice LC header. This is
  inferred from the burst types the HR_C6000 is known to handle and is the
  part most likely to need fixing on the radio.
- Both DMR and DMR2 send and receive data. Messages are sent on the current
  channel, which must already be in DMR or DMR2.

### 1.3 Messenger changes

- Messages → New Message → **Transport** opens a list: RTTY, POCSAG, APRS
  text, **DMR**, **CW**, **Hell**, **DTMF**.
- **Hellschreiber** (Feld-Hell, `protocols/data/hell.c`): text as a keyed
  1000 Hz tone, 245 pixels a second, read on fldigi or any SDR waterfall.
- **DTMF** (`protocols/data/dtmf.c`): digit strings, 100 ms tones and gaps,
  for repeater control and identification.
- CW messages are a transport like the others (no recipient). The separate
  CW item left the Messages menu; CW speed and keying moved back to
  Settings → CW.

| Transport | Recipient | Longest message |
|---|---|---|
| RTTY | Numeric ID | 20 |
| POCSAG | RIC | 40 |
| APRS text | Callsign | 67 |
| DMR | DMR ID | 64 |
| CW | — | 52 |
| Hell (Hellschreiber) | — | 52 |
| DTMF | — | 52 digits: 0–9, `*`, `#`, A–D |

CW, Hell and DTMF are sent by the CW mode from the CW message (Settings →
CW → Message, which the messenger overwrites), through the MCU audio path:
they transmit on a stock radio. Hell and DTMF are transmit only.

### 1.4 Host link and `rtxctl.py`

- **Radio** (`core/hostlink.c`): a thread on the USB serial port. It runs
  commands from the PC (mode, frequency, power, DMR settings, keys, PTT,
  audio, messages, DMR packets, raw bursts) and sends events (received
  messages and packets, spy, screen, audio). Settings changes go through the
  UI thread (`EVENT_HOST`), never straight to the radio.
- **Linux emulator:** the USB port is a pseudo-terminal
  (`platform/mcu/x86_64/drivers/usb_vcom.c`), linked at
  `/tmp/openrtx_hostlink`.
- **PC** (`scripts/rtxctl.py`): a command line tool, standard library only
  (pyserial is used when installed, needed on Windows). It also does IP over
  DMR, file transfer and an emulation window.
- **Shared port in debug builds:** `printf` text and link frames share the
  port. Frames are SLIP-delimited and written whole; each `printf` write ends
  with a SLIP END byte, so the PC tells text from frames.

### 1.5 Fixes found on the way

- `core/cps.h` included `rtx/rtx.h` before `hwconfig.h`: a file including
  `cps.h` first saw `rtxStatus_t` without its `CONFIG_DMR` fields, a
  different layout from the rest of the firmware.
- USB writes on the STM32 were not thread safe; `vcom_writeBlock()` now
  takes a mutex.
- The channel's DMR defaults (colour code 1, timeslot 1) moved from the UI to
  `cps_setDmrDefaults()`, shared by the UI and the host link.

### 1.6 Tests

| Test | Covers |
|---|---|
| `DMR2 Codec2 Vocoder Test` | CRC-8, Codec2 frames in DMR frames, muting |
| `DMR SMS Test` | CRC-32 and data header CRC on captured traffic, TMS from another implementation, packets of any SAP, limits |
| `DMR LRRP Test` | Location reports captured by ok-dmrlib, round trips, the report layout BrandMeister takes, APRS gateway IDs |
| `Host Link Frame Test` | SLIP and frame CRC, against vectors shared with the PC tool |
| `Hellschreiber and DTMF Test` | Hell font, pixel order and timing; DTMF tones decoded back with Goertzel filters |
| `Host Link NVM Test` | NVM commands on the emulator's NVM files: area list, write and read back, lengths, bounds, unknown area, area without erase, the emulated NOR flash (erase, writes only clear bits) |
| `File System Test` | `core/fs.h` on the emulated flash: blank volume, remount, append, seek, directories, rename, remove, errors, EBUSY with files open, a 40 kB file, usage, format |
| `Log Test` | `core/log.h`: line format, lines kept without a volume, long lines cut, drops counted, ring wrap, rotation |
| `Host Link FS Test` | FS_* commands: no volume, the format word, info, chunked write and read back, append offsets, list paging, rename, remove, bad requests |
| `scripts/test_rtxctl.py` | PC framing, debug text split, screen decoding, IP to DMR ID; backup and restore against a fake NOR flash (changed units only, erase, read back); file commands against a fake file system (list paging, chunked get, put through a temporary name, a lost response, `fs-format --yes`, `log`) |
| `scripts/test_size_report.py` | ELF and linker-script reading, region use, baseline, threshold |
| Emulator, by hand | ping, status, frequency, mode, power, errors, keys, screen mirror; `memory`, `nvm`, `backup --verify`, `restore` with and without `--yes`, a second backup equal to the restored image; `ls` without a volume, `fs-format` with and without `--yes`, `df`, `put`, `get` (5000 random bytes back equal), `mkdir`, `rm` of a full and an empty directory, `log`, the files and the log after a restart |

---

## 2. Tutorial

### 2.1 Setup

On Linux, give your user access to the serial port (group `uucp` on Arch,
`dialout` on Debian and Ubuntu), then log in again:

```sh
sudo usermod -aG uucp "$USER"     # or dialout
```

Build and flash with the branch script (Docker devcontainer):

```sh
scripts/build_flash_mduv3x0.sh mduv3x0p          # release
scripts/build_flash_mduv3x0.sh --debug mduv3x0p  # debug: diagnostics too
```

The radio appears as `/dev/ttyACM0`. Check the link:

```sh
scripts/rtxctl.py ping
# <name>: host link v1, commands up to 508 bytes
```

The name is the model from the radio's calibration data (`Linux` on the
emulator).

```sh
scripts/rtxctl.py status
```

### 2.2 Trying it without a radio

The Linux emulator has the same host link. Its shell quits at end of input,
so keep stdin open:

```sh
meson setup build_linux && meson compile -C build_linux openrtx_linux
cd build_linux && sleep infinity | ./openrtx_linux
# Host link on /dev/pts/7 (/tmp/openrtx_hostlink)
```

`rtxctl.py` picks `/tmp/openrtx_hostlink` by itself when it exists. DMR is
not built for Linux, so DMR commands answer "not supported".

### 2.3 Tuning

```sh
scripts/rtxctl.py status
scripts/rtxctl.py mode fm
scripts/rtxctl.py freq 433.450              # simplex
scripts/rtxctl.py freq 439.575 431.975      # RX, TX: repeater
scripts/rtxctl.py power 1000                # mW
scripts/rtxctl.py key enter down enter      # as on the keypad
```

Changes apply to the active channel or VFO, as if made on the keypad. In VFO
mode they are saved with the VFO about 2 s later; on a memory channel they
last until you change channel (see [Channel programming](#4-channel-programming)).

### 2.4 DMR setup

1. Set your DMR ID on the radio: Settings → DMR → DMR ID. Without it the
   radio refuses to transmit DMR.
2. Put the channel in DMR, and set colour code and timeslot:

   ```sh
   scripts/rtxctl.py mode dmr
   scripts/rtxctl.py dmr --cc 1 --ts 2
   ```

   The talkgroup is the channel's contact from the codeplug (TG 9 when the
   channel has none); the host link cannot set it yet.

### 2.5 DMR text messages

From the radio: Messages (long F1) → New Message → Transport → DMR, then
Recipient (DMR ID) and Message. From the PC:

```sh
scripts/rtxctl.py sms 2308094 "hello from the PC"
scripts/rtxctl.py sms -f standard 2308094 "to an AnyTone"
scripts/rtxctl.py monitor                   # received messages and packets
```

Received messages also land in the radio's inbox.

**Position reports**: on a DMR channel to BrandMeister, with a GPS fix,
Messages → DMR: Send Position. The position appears on APRS-IS under the
callsign registered for the DMR ID.

**CW, Hellschreiber and DTMF** need no particular channel: the radio switches
to the CW mode for the transmission and back.

```sh
scripts/rtxctl.py cw "CQ DE OM1ABC"         # at the CW speed and keying
scripts/rtxctl.py hell "CQ DE OM1ABC"       # read it in fldigi, Feld-Hell
scripts/rtxctl.py dtmf "*12345#"            # repeater control
```

### 2.6 DMR2 voice

Both radios need this firmware. Select DMR2 (Macro Menu key 5 after DMR, or
`rtxctl.py mode dmr2`), same frequency, colour code and timeslot, and talk.
Before using a network, check it is transparent with a **private call to the
BrandMeister Parrot (9990)**: if you hear yourself, the path passes Codec2.
Use private calls or an unused talkgroup: other users' radios hear muted or
garbled audio.

### 2.7 Data over DMR

Packets go to a DMR ID on the current DMR or DMR2 channel, about 1.6 kbit/s:

```sh
scripts/rtxctl.py send-data 2308094 --hex 48656c6c6f --sap 9
scripts/rtxctl.py send-data 2308094 --file small.bin
```

**Files.** On the receiving PC, then on the sending one:

```sh
scripts/rtxctl.py file-recv --out received/
scripts/rtxctl.py file-send 2308094 photo.jpg
```

Each 491-byte chunk is acknowledged and sent again up to five times, 15 s
apart.

**IP over DMR.** On each PC, with its radio:

```sh
sudo scripts/rtxctl.py tun
# dmr0: 12.35.55.252/8, radio N is 12.N
```

Radio N has address 12.N (DMR ID 2308092 = 0x2337FC → 12.35.55.252). Then
`ping 12.35.55.254` reaches the radio with DMR ID 2308094. The MTU is 500.
Amateur rules apply: most countries forbid encryption, so no SSH or TLS.
Single packets are sent once; with `--confirmed` the other radio answers and
lost parts are sent again. It answers only with Settings > DMR Extras >
Data ack on. Details: [docs/specs/ip-over-dmr.md](docs/specs/ip-over-dmr.md).

The radio can also be a network card by itself: main menu > USB Network. The
host link then runs over UDP: `rtxctl.py -p udp status`. It needs a password,
set on that page or in the settings file (`rtxctl.py config pull` and
`config push` over the serial port). `rtxctl.py` takes it from
`OPENRTX_PASSWORD`, from the file named by `OPENRTX_PASSWORD_FILE`, or asks;
never from the command line. Without a password only `ping` works. Files with
passwords and the raw NVM stay with the serial port.

The page also has a web server for http://12.255.255.1/ and small test
services, off by default: [docs/specs/net-services.md](docs/specs/net-services.md).

By radio, if the other radio allows it (USB Network > By radio > Host link):
`rtxctl.py -p udp:12.35.55.254 status`, through a radio with a PC on USB
Network. It reads, and may set the channel; it never transmits, writes files
or flash, and has no events. With other addresses (USB Network > Addresses)
the own radio is `-p udp:10.184.255.1`.

**Raw bursts**, for experiments with other formats: a data header, then rate
1/2 blocks, 12 bytes each, sent as given:

```sh
scripts/rtxctl.py send-bursts --file bursts.bin
```

### 2.8 Spy

```sh
scripts/rtxctl.py spy
# 17:02:11 RX voice 2308094 > 91 FID 0x4f: 8a3c...
# 17:02:12 TX data burst type 6 2308092 > 2308094: 0240...
```

Every voice frame and data burst crossing the HR_C6000, both directions. If
the PC falls behind, frames are dropped, not delayed.

### 2.9 Emulation

```sh
scripts/rtxctl.py emulate --audio --mic
```

A window with the radio's screen. PC keys map to the radio:

| PC | Radio |
|---|---|
| 0–9, `*`, `#` | Keypad |
| Enter / Esc, Backspace | Green / red |
| Arrows | Arrows |
| F1–F6 | Function keys |
| `m` | MONI |
| `+` / `-` | Volume |
| Shift + key | Long press |
| Space (hold) | PTT |

The first key only wakes the radio from standby, as on the keypad. Audio
needs `aplay`/`arecord` and works in DMR and DMR2 only. Audio from scripts:

```sh
scripts/rtxctl.py audio-rx | aplay -f S16_LE -r 8000 -c 1
arecord -f S16_LE -r 8000 -c 1 | scripts/rtxctl.py audio-tx
```

### 2.10 Debug builds

```sh
scripts/rtxctl.py console          # debug text
scripts/rtxctl.py --log monitor    # debug text on stderr, plus a command
```

Only one program can have the port open, so use `--log` instead of a second
terminal. A plain terminal on the port shows the text with a stray `À` (0xC0)
after each write.

### 2.11 Backup and restore

Save everything the radio keeps before flashing a new firmware, and keep the
directory: the factory calibration cannot be made again.

```sh
scripts/rtxctl.py nvm               # expected on an MD-UV3x0, not yet run
#  0  External flash            16777216 bytes  read/write, erase 4096 bytes
#  1  Cal. data 1                    256 bytes  read only
#  2  Cal. data 2                    256 bytes  read only
#  3  Hw info                        256 bytes  read only
#  4  Settings                    131072 bytes  read only
scripts/rtxctl.py backup backups/2026-12-23 --verify
```

`backup` writes one `NN-name.bin` per area and `manifest.json` (radio name,
time, size and SHA-256 of each area). `--verify` reads each area twice and
names the ranges where the two reads differ; use it. With 16 reads in
flight (3.1) the 16 MiB flash should take under a minute per read on the
radio (estimated from the USB limits, not yet measured), 4 s on the
emulator; it was 27 minutes before.

`restore` writes one area back: only the external flash (the TYT codeplug,
the contact and ID database, the inbox) is writable. The calibration and the
hardware information are read only in the driver, and the settings are
written only by the firmware.

```sh
scripts/rtxctl.py restore backups/2026-12-23 "External flash" --yes
```

It refuses a backup of another radio name or area size (`--force` writes it
anyway), and refuses while the radio transmits. It reads each 4 kB sector
first and leaves it alone if it matches, so an interrupted restore is
simply run again. Restart the radio afterwards: the firmware keeps what it
read at boot.

`memory` reports the heap: size, free now, and the lowest free since boot,
whose difference is the peak use (0 on the emulator, which does not count).

### 2.11a RSSI calibration and squelch

With a signal generator at a known level on the RX frequency (in dBm at
the antenna connector):

```sh
scripts/rtxctl.py freq 145.5
scripts/rtxctl.py rssi-cal --measure -100   # sets the VHF offset
scripts/rtxctl.py freq 433.5
scripts/rtxctl.py rssi-cal --measure -100   # sets the UHF offset
scripts/rtxctl.py rssi-cal 3 -2             # or set both by hand
scripts/rtxctl.py squelch -115
scripts/rtxctl.py status                    # RSSI, raw RSSI, offsets, squelch
```

### 2.11b Band scope and fox hunt

```sh
scripts/rtxctl.py scope start 145.5             # open the scope there
scripts/rtxctl.py scope set --step 25 --bins 128 --waterfall off
scripts/rtxctl.py scope read                    # one line per bin
scripts/rtxctl.py scope watch                   # every new sweep
scripts/rtxctl.py scope listen 145.525          # stop sweeping, listen
scripts/rtxctl.py scope listen                  # sweep again
scripts/rtxctl.py scope stop
scripts/rtxctl.py fox start                     # the fox hunt screen
scripts/rtxctl.py fox set --beep on --pitch 300-3000
scripts/rtxctl.py fox watch                     # level, maximum, pitch
scripts/rtxctl.py fox reset                     # forget the maximum
scripts/rtxctl.py fox                           # with distance and bearing
```

Variants to try on the radio (also in Settings > Scope & Fox):

```sh
scripts/rtxctl.py scope set --wrap wrap         # past 174 MHz on to 400 MHz
scripts/rtxctl.py scope set --settle 1000 --first keep
scripts/rtxctl.py scope set --decay hold --top -67
scripts/rtxctl.py scope watch --period 1000     # a sweep a second
scripts/rtxctl.py fox set --volume 50 --top -60 --beep-period 300
scripts/rtxctl.py fox watch --period 200
```

### 2.11c Channel scan

```sh
./scripts/rtxctl.py scan start mem         # on the MEM screen
./scripts/rtxctl.py scan start vfo --lower 144 --upper 146
./scripts/rtxctl.py scan watch             # stops and resumes
./scripts/rtxctl.py scan skip 3 on         # leave channel 3 out
./scripts/rtxctl.py scan priority 1 --interval 2
./scripts/rtxctl.py scan settings --resume time --dwell 5 --ptt stay
./scripts/rtxctl.py scan stop
```

Channel numbers are from 1, as in the channel list. On the radio, `*` on
a main screen starts the scan; in the channel list `*` marks a channel to
skip (`x`) and `#` makes it the priority channel (`P`).

### 2.11d A/B sides and dual watch

On the radio MONI + `*` shows the other side and MONI + `#` turns dual watch
on or off; its settings are at the end of Settings > Radio. Over USB:

```sh
scripts/rtxctl.py dual b                    # show side B
scripts/rtxctl.py freq 433.5                # SET_FREQ edits the side shown
scripts/rtxctl.py dual a
scripts/rtxctl.py dual set --on on --mode stay --quiet 3 --interval 1.5
scripts/rtxctl.py dual set --hold 2 --settle 0.09 --alert once --ptt shown
scripts/rtxctl.py dual status               # sides, settings, receiving where
scripts/rtxctl.py dual monitor              # print each change (event 0x4B)
```

### 2.12 Memory use of a build

```sh
scripts/size_report.py build_cm4/openrtx_mduv3x0p_mod \
    --ld platform/mcu/STM32F4xx/linker_script_MDx.ld
#   region          used      size     use   change
#   flash         434060    868352   50.0%       +0
#   smallram       33592     65536   51.3%       +0
#   largeram       40960    130560   31.4%       +0
#   heap left      89600                         +0  (before thread stacks)
```

`--update` stores the image as its baseline in `scripts/size_baseline.json`;
`--compare old.elf` lists the symbols that grew most. It fails past 90 %
flash or 85 % CCM (`smallram`).

### 2.13 Files

The firmware can keep files in a littlefs volume over the external flash
([docs/specs/flash-files.md](docs/specs/flash-files.md)), `CONFIG_FLASH_FS`:
on the emulator a 16 MiB `flash.bin` next to its `state.bin`, on the
MD-UV3x0 the whole 16 MB flash. The radio's flash holds the TYT codeplug
until it is migrated (2.14), so nothing is formatted there by itself.

```sh
(echo "rssi -140"; sleep infinity) | build_linux/openrtx_linux &
scripts/rtxctl.py -p /tmp/openrtx_hostlink ls
# Error: no file system on the radio: rtxctl.py fs-format (ENODEV)
scripts/rtxctl.py -p /tmp/openrtx_hostlink fs-format --yes
scripts/rtxctl.py -p /tmp/openrtx_hostlink put notes.txt /notes.txt
scripts/rtxctl.py -p /tmp/openrtx_hostlink ls /
#        -  log/
#       18  notes.txt
scripts/rtxctl.py -p /tmp/openrtx_hostlink get /notes.txt -
scripts/rtxctl.py -p /tmp/openrtx_hostlink log
#   1798065448.992 I boot: OpenRTX v0.4.5-174-ga1bc20f4
#   1798065448.993 I fs: mounted
scripts/rtxctl.py -p /tmp/openrtx_hostlink df
```

A blank volume is never formatted by itself: `fs-format --yes` does it, and
erases every file. `put` writes `<path>~` and renames it at the end, so a
transfer cut short leaves the old file. `log --previous` also prints the
file before the current one. A log thread writes the file 5 s after a
line, and only while the squelch is closed: the emulator's default RSSI
(-100 dBm) opens it, hence `rssi -140`. The radio menu (Settings, Radio)
sets this: Log During RX (Off, On, or once the RAM buffer is 50/75/90 %
full), Log Period (1, 5, 15, 60 s), Log Level (Error to Debug) and Log
Buffer (1-8 KB, at the next boot). With Log During RX Off a long busy
channel fills the buffer, and the lines past it are dropped and counted.

Without `rtxctl.py`, Settings > Radio > USB Files shows the whole volume
to the PC as an MTP device, as a phone does (a file manager on Linux
through gvfs or `jmtpfs`, Windows Explorer): copy, rename, delete, make
folders ([docs/specs/mtp.md](docs/specs/mtp.md), `CONFIG_USB_MTP`). While
that screen is shown there is no serial port, so `rtxctl.py` and every
host link command wait until Back is pressed. The emulator has no USB
device and no USB Files entry.

### 2.14 Moving the codeplug into files

Only when you decide to: the TYT layout is overwritten, and only the
backup brings it back. Tested on the emulator only, not yet on a radio.

```sh
scripts/rtxctl.py backup backups/2026-12-24 --verify   # first, always
scripts/rtxctl.py migrate --backup backups/2026-12-24
# 1 contacts, 2 channels, 1 zones, 0 rxgroups, saved in backups/2026-12-24
# Error: checked and exported, nothing changed on the radio: add --yes ...
scripts/rtxctl.py migrate --backup backups/2026-12-24 --yes
# codeplug written to /cps/codeplug.rtxc: restart the radio, ...
```

`migrate` refuses a backup not made with `--verify`, of another radio,
older than an hour, whose files do not match their checksums, or that the
radio no longer matches (the small areas whole, the flash at 32 places).
It reads the codeplug over the host link (`CPS_READ`), saves
`codeplug.rtxc` and `rxgroups.bin` in the backup directory, and only with
`--yes` formats the flash, writes `/cps/` and reads it back. Restart the
radio. `export-codeplug DIR` saves the two files without touching the
radio; `scripts/rtxc_editor.py` edits `codeplug.rtxc`.

The TYT user database (DMR ID to name) does not come along: build a new
one on the PC (2.15a). On the first boot with a volume the settings move
from the MCU sector into `/sys/settings.bin`, and received messages go to
`/sms/inbox/` files (2.15a). To go back to the stock firmware:

```sh
scripts/rtxctl.py restore backups/2026-12-24 "External flash" --yes
```

which unmounts the volume first; the radio refuses raw NVM writes to the
flash while a volume is mounted.

### 2.14a Settings, inbox and DMR users in files

With a volume mounted ([docs/specs/storage-on-fs.md](docs/specs/storage-on-fs.md)):

- `/sys/settings.bin`: settings and VFO, saved a few seconds after a
  change. Taken once from the MCU settings sector, which stays as it was
  (without a volume the radio saves there as before). A file that does not
  check is renamed `/sys/settings.bad` and the radio starts from the
  sector or the defaults. `rtxctl.py get /sys/settings.bin` keeps a copy.
- `/sms/inbox/00` to `3F`: the received messages, one file per 36.
- `/db/users.bin`: the DMR user database; during a DMR call the main
  screen shows the caller's callsign and name instead of the ID.

```sh
scripts/rtxctl.py userdb-build user.csv users.bin --prefix 231   # on the PC
scripts/rtxctl.py userdb-import user.csv --prefix 231,262        # to the radio
```

The CSV is radioid.net's `user.csv` (or any CSV with `RADIO_ID`,
`CALLSIGN` and `FIRST_NAME` columns). Each user takes 24 bytes; the whole
world (about 300 000 users) is 7 MB and slow to copy at 256 bytes per
command, so `--prefix` (IDs starting with these digits, the country code)
or `--limit` keep it small. `rtxctl.py rm /db/users.bin` removes it.

### 2.15 Scripting

`rtxctl.py` is importable:

```python
import sys; sys.path.insert(0, "scripts")
import rtxctl as r

link = r.Link(r.default_port())
print(link.status())
link.command(r.CMD_SET_FREQ, r.struct.pack("<II", 433_450_000, 0))
link.set_events(r.EVENTS_MESSAGES)
for event in r.next_events(link, timeout=10):
    r.print_event(event, False)
link.close()                       # also turns events off
```

Or write a command file and run it on one open link with
`rtxctl.py run FILE [--keep-going]`. Each line is an rtxctl command as typed
on the command line (`mode fm`, `rec start --mic`); `#` starts a comment.
Upper-case keywords add control:

| Line | Does |
|------|------|
| `DELAY <s>` | sleeps, seconds as a decimal |
| `LOOP <n>` ... `END` | repeats the block n times; blocks nest |
| `IF <command>` ... `ELSE` ... `END` | runs the command, then the first block if it succeeded, else the `ELSE` block |
| `ECHO <text>` | prints the text |
| `STOP` | ends the script |

The whole file is checked before anything runs. A failed command stops the
script with `file:line` and exit status 1; `--keep-going` reports it and
goes on. `scripts/examples/rtxctl/memo_test.txt` records a 5 s microphone
memo and lists the recordings.

---

## 3. Host link reference

The source of truth is `openrtx/include/core/hostlink.h`; this section
explains it.

### 3.1 Transport and framing

- USB CDC serial port (baud rate irrelevant), or the emulator's
  pseudo-terminal.
- Frames are SLIP encoded (RFC 1055): `END` 0xC0 before and after,
  `END` → `ESC ESC_END` (0xDB 0xDC), `ESC` → `ESC ESC_ESC` (0xDB 0xDD).
- Decoded frame:

  ```text
  | type (1) | sequence (1) | payload | CRC-16 (2, big endian) |
  ```

  CRC-16/XMODEM (poly 0x1021, init 0) over type, sequence and payload;
  check value 0x31C3 for `123456789`.
- Payload fields are **little endian**.
- **Commands** come from the PC. The radio answers each with type
  `command | 0x80`, the same sequence number, and a payload starting with a
  status byte. Frames with a bad CRC get no response; the PC tool waits
  0.5 s and sends again, three times.
- **Several commands in flight:** the radio takes the commands from its
  USB buffer (1024 bytes) one after the other and answers each in turn, in
  order, so the PC may send more before the first response. Keep the
  frames not yet answered under 768 encoded bytes, or the buffer drops the
  oldest. `rtxctl.py` does this only for commands that may run twice
  (`NVM_READ`, and `NVM_WRITE` of one erased sector): up to 16 in flight,
  and when a response is missing it sends the unanswered ones again. Every
  firmware with the host link allows it; nothing in the protocol changed.
  Any other command: wait for its response.
- **Events** come from the radio unprompted, sequence 0, once enabled with
  `SET_EVENTS`. `DMR_TX_DONE` is always sent.
- Largest command payload: **508 bytes** (`HOSTLINK_FRAME_MAX` 512 minus
  header and CRC), so an escaped frame always fits the radio's buffer.
- **Debug text** (debug builds): any chunk between END bytes that is not a
  valid frame. Each `printf` write ends with an END.

### 3.2 Status codes

Responses and `DMR_TX_DONE` carry 0 or minus one of these (Linux errno
numbers, whatever the radio's C library uses):

| Code | Name | Meaning |
|---|---|---|
| 0 | OK | Done |
| 1 | EPERM | Not in the right mode (e.g. DMR command outside DMR/DMR2), or a text or picture while TX is disabled: receive-only channel, menu open, locked, standby |
| 2 | ENOENT | No such NVM area or file |
| 5 | EIO | Other error (also a corrupt file system) |
| 9 | EBADF | File not open for that |
| 11 | EAGAIN | Try again |
| 12 | ENOMEM | Out of memory |
| 16 | EBUSY | Queue full: send again (audio, DMR data); transmitting; files open |
| 17 | EEXIST | File or directory exists |
| 19 | ENODEV | No file system mounted |
| 20 | ENOTDIR | Not a directory |
| 21 | EISDIR | Is a directory |
| 22 | EINVAL | Bad payload |
| 27 | EFBIG | File too large |
| 28 | ENOSPC | File system full |
| 34 | ERANGE | Frequency outside the radio's bands |
| 36 | ENAMETOOLONG | File name over 63 bytes |
| 39 | ENOTEMPTY | Directory not empty |
| 95 | ENOTSUP | Unknown command, or feature not on this radio |
| 110 | ETIMEDOUT | Repeater did not answer the wake-up |
| 125 | ECANCELED | The mode was left before the packet went out |

### 3.3a Code allocation

Every branch takes its command and event codes from this table, so that
branches merge without renumbering. A feature group with more than a few
operations uses one code and an operation byte first in the payload
(`op u8`), so the 7-bit command space (the top bit marks a response) does
not run out. Codes not listed are free; take a new one by adding it here
first, on `mduv3x0p-features`.

| Codes | Group | Owner | Form |
|---|---|---|---|
| 0x01-0x0B | System (ping, status, frequency, mode, DMR, power, events, memory, bootloader, crash report, stacks) | existing | one code each |
| 0x0C, 0x0D | SET_RSSI_CAL, SET_SQUELCH (were 0x0B, 0x0C on `m3-signal-dcs`) | M3 | one code each |
| 0x0E, 0x0F | free (system) | | |
| 0x10-0x1F | Messaging and DMR data (0x10-0x12 used) | existing, M2 | one code each |
| 0x20-0x2F | Remote control: keys, screen, PTT, audio (0x20-0x23 used) | existing | one code each |
| 0x30-0x3F | Raw NVM (0x30-0x33 used) | existing | one code each |
| 0x40-0x4F | **Events only** (radio to PC), no commands; 0x40-0x45 used, new events from 0x46 | all | |
| 0x50-0x5F | File system (were 0x40-0x48 on `m11-littlefs`): 0x50-0x58 files, 0x59 CPS_READ, 0x5A FS_UNMOUNT | M11 | one code each |
| 0x60 | SCAN | M4 | op u8 |
| 0x61 | DUAL_WATCH | M5 | op u8 |
| 0x62 | SCOPE | M6 | op u8 |
| 0x63 | FOX_HUNT | M6 | op u8 |
| 0x64 | SSTV | M10 | op u8 |
| 0x65 | C6000 digital on stock | M9 | op u8 |
| 0x66 | LOG | M12 | op u8 |
| 0x67 | REPEATER_SHIFT / TX_STATUS | M12 | op u8 |
| 0x68 | M17 extras | M13 | op u8 |
| 0x69 | CONFIG: reload settings, export or import CSV codeplug, settings profiles (docs/specs/settings-profiles.md) | file configuration | op u8 |
| 0x6A | RECORDER: record, stop, play, list | voice recorder (M11) | op u8 |
| 0x6B | TRACE (kept trace) | crash diagnostics | index u8 |
| 0x6C | KISS: AX.25 frames for a KISS TNC on the PC (docs/specs/kiss-tnc.md) | kiss-tnc | op u8 |
| 0x6D | XFER: file transfer and zone share | file transfer | op u8 |
| 0x6E, 0x6F | SCRIPT, CHANNEL | scripts | op u8; index u16 |
| 0x70 | SONDE: weather balloons heard (docs/specs/radiosonde.md) | decoders | index u8 |
| 0x71 | free | | |
| 0x72 | OOK_RX: what the mode OOK hears | decoders | op u8 |
| 0x73 | SAVE_CHANNEL: what is tuned as a new channel (docs/specs/channel-tools.md) | codeplug | flags u8, name |
| 0x74-0x7F | free | | |

Event codes for features: 0x46 SCAN, 0x47 SCOPE, 0x48 FOX_HUNT, 0x49
SSTV, 0x4A LOG, 0x4B DUAL_WATCH, 0x4C C6000, 0x4D RECORDER, 0x4E KISS (a received AX.25 frame, sent whatever the mask); 0x4F
free. The
`SET_EVENTS` mask bits: 0x01-0x10 existing, **0x20 SCAN (M4)**,
**0x40 DUAL_WATCH (M5)**, **0x80 C6000 (M9)**: the u8 mask is full. SSTV (0x49) is always sent; scope and fox hunt (0x47, 0x48) are
switched by their own EVENTS op. The first branch that needs more bits
widens the mask to u32, keeping a one-byte payload valid.

### 3.3 Commands

| Code | Command | Payload | Response after status |
|---|---|---|---|
| 0x01 | PING | — | version u8, max payload u16, name 10 B |
| 0x02 | STATUS | — | see 3.5 |
| 0x03 | SET_FREQ | RX u32 Hz, TX u32 Hz (0: = RX) | — |
| 0x04 | SET_MODE | mode u8 (3.6) | — |
| 0x05 | SET_DMR | colour code u8 (0–15), timeslot u8 (1–2) | — |
| 0x05 | SET_DMR | target kind u8 (0 the channel's contact, 1 talkgroup, 2 private), ID u32: whom PTT calls for the channel in use | — |
| 0x06 | SET_POWER | mW u32 | — |
| 0x07 | SET_EVENTS | mask u8 (3.4) | — |
| 0x08 | MEMORY | — | heap size u32, free u32, lowest free since boot u32 (0 if not counted) |
| 0x09 | BOOTLOADER | — | — then the radio restarts into its DFU mode and stays there until flashed (ENOTSUP, EBUSY in TX) |
| 0x0A | CRASH_REPORT | — | text: the reset cause, then the kernel's error text of the previous run (ENOTSUP without a crash log) |
| 0x0B | STACKS | — | per thread: name (8, null padded), stack size u32, lowest free u32; empty where not profiled |
| 0x0C | SET_RSSI_CAL | VHF i8, UHF i8 (dB, ±50) | — (ERANGE beyond, ENOTSUP without `CONFIG_RSSI_CAL`) |
| 0x0D | SET_SQUELCH | dBm i8 (−127 to −61) | — (ERANGE outside, ENOTSUP without `CONFIG_RSSI_CAL`) |
| 0x10 | SEND_SMS | transport u8, destination u32, ASCII text | — |
| 0x11 | SEND_DMR_DATA | destination u32, SAP u8, flags u8 (below), data ≤ 500 | — then `DMR_TX_DONE` |
| 0x12 | SEND_DMR_BURSTS | 2–41 × 12 B: data header, rate 1/2 blocks | — then `DMR_TX_DONE` |
| 0x20 | KEY | keys u32 (3.6), flags u8 (bit 0 long press) | — |
| 0x21 | SCREEN | — | — (next screen events carry all rows) |
| 0x22 | PTT | on u8 | — |
| 0x23 | AUDIO | 160 × s16, 8 kHz (320 B) | — (EBUSY: send again) |
| 0x30 | NVM_INFO | area u8 | size u32, erase unit u32, flags u8 (bit 0 writable, bit 1 erase before write), name; ENOENT past the last area |
| 0x31 | NVM_READ | area u8, offset u32, length u16 (1–512) | the bytes |
| 0x32 | NVM_ERASE | area u8, offset u32 (erase-unit aligned) | — (ENOTSUP without erase, EBUSY in TX) |
| 0x33 | NVM_WRITE | area u8, offset u32, bytes (1–256) | — (ENOTSUP if read only, EBUSY in TX) |
| 0x60 | SCAN | op u8, then the op's payload (below) | the op's response (ENOTSUP without `CONFIG_SCAN`) |
| 0x61 | DUAL_WATCH | op u8, then: 0 STATUS —; 1 SELECT side u8 (0 A, 1 B); 2 ENABLE on u8; 3 GET —; 4 SET the GET layout (12 B, or its first 6) | STATUS: see 3.5; GET: see 3.5; others — (ENOTSUP without `CONFIG_DUAL_WATCH`) |
| 0x62 | SCOPE | op u8, then by operation (below) | by operation |
| 0x63 | FOX_HUNT | op u8, then by operation (below) | by operation |
| 0x64 | SSTV | op u8, then: 0x00 STATUS —; 0x01 ROW row u8; 0x02 GET_SETTINGS —; 0x03 SET_SETTINGS speaker u8, TX source u8 [, saving u8, kept u8]; 0x04 SAVE_STATUS — | STATUS: SSTV status (below); ROW: SSTV status, then that screen row as 160 × RGB565 u16; GET_SETTINGS: speaker u8 (0/1), TX source u8 (0 test card, 1 screen), with the saver also saving u8 (`enum sstvSaveMode`) and pictures kept u8 (index of `sstvSave_keepCount()`); SET_SETTINGS: —; SAVE_STATUS (9 B): busy u8, then u16 each since boot: saved, discarded (too few rows), failed, rows dropped (ENOTSUP without `CONFIG_SSTV_SAVE`). Saved pictures are files under `/sstv` (`rtxctl.py sstv-list`, `sstv-save --saved`) (ENOTSUP without SSTV receive) |
| 0x65 | C6000 | op u8, then: 0x00 STATUS —; 0x01 GET_DEVIATION mode u8; 0x02 SET_DEVIATION mode u8, Hz u16 (0 default); 0x03 GET_OPTIONS —; 0x04 SET_OPTIONS 8 × u8 | STATUS: 26 bytes, see 3.5; GET_DEVIATION: setting Hz u16, default u16, Mod1 u8, Mod2 u8, clipped u8 (the last three 0 off the modem); SET_DEVIATION: — (ERANGE out of 1000–4000 Hz); GET_OPTIONS: selectable u8, then path, RX invert VHF, RX invert UHF, TX invert, RX gain 1–7, idle, dibits, timeout (u8 each); SET_OPTIONS: — (EINVAL out of range). ENOTSUP for an op the build lacks or another mode |
| 0x66 | LOG | op u8, then: 0x00 INFO —; 0x01 READ first u32 (0 the newest), count u8 (1–15); 0x02 HEARD —; 0x03 CLEAR —; 0x04 ENABLE on u8; 0x05 EVENTS on u8 | INFO: records u32, appended since boot u32, dropped u32, on u8; READ, HEARD: count u8, then the 32-byte records (docs/specs/event-log.md), newest first; others — (ENOTSUP without `CONFIG_EVENT_LOG`) |
| 0x67 | SHIFT | op u8, then: 0x00 GET —; 0x01 SET direction u8 (0 simplex, 1 plus, 2 minus), offset u32 Hz (0 the band's usual); 0x02 SETTINGS region u8 (0–2), auto u8; 0x03 TX_STATUS — | GET: region u8, auto u8, direction u8, RX u32, TX u32, offset u32, band plan shift i32, usual offset u32; SET: — (ERANGE outside the bands); TX_STATUS: in TX u8, ms u32, power mW u32, battery mV u16, mic level u8, timer s u16 (0 off), status line on u8. ENOTSUP for an op the build lacks |
| 0x68 | M17 | op u8, then: 0x00 STATUS —; 0x01 BERT mode u8 (0 off, 1 receive, 2 the PTT sends BERT); 0x02 BERT_CLEAR —; 0x03 COMMAND command u8 (0 link, 1 unlink, 2 info, 3 echo), when u8 (0 next PTT, 1 now, 2 as the Cmd Send setting), for a link module u8 then the reflector name (1–8); 0x04 DEST text (0–9 B, empty clears); 0x05 SETTINGS cmd send u8 (0 PTT, 1 now), cmd length u8 (0 240 ms, 1 480 ms, 2 1 s), busy wait u8 (0 off, 1 2 s, 2 5 s, 3 10 s) | STATUS (41 B): BERT mode u8, locked u8, frames u32, bits u32, errors u32, corrected u32, last heard 10 B, destination 10 B, cmd send u8, cmd length u8, busy wait u8; COMMAND: — (EPERM outside M17 or with TX disabled; echo always on the PTT); others —. The destination book is the file `/m17/dest.txt` (FS commands). ENOTSUP for an op the build lacks |
| 0x70 | SONDE | index u8, 0 the last heard | see 3.5 (EPERM outside the mode SONDE, ENOENT past the last) |
| 0x73 | SAVE_CHANNEL | flags u8 (1: into the zone in use), name of 0 to 16 characters, none for a proposed one | position u16 from 0, in the zone u8 (EINVAL bad name, ENOENT no zone in use) |
| 0x50 | FS_INFO | — | block size u32, block count u32, blocks used u32 |
| 0x51 | FS_LIST | first entry u16, path | entries from that one, as many as fit in 512 B: type u8 (1 file, 2 directory), size u32, name length u8, name; none past the end |
| 0x52 | FS_STAT | path | type u8, size u32 |
| 0x53 | FS_READ | offset u32, length u16 (1–512), path | the bytes; fewer at the end of the file |
| 0x54 | FS_WRITE | offset u32, path length u8, path, bytes (0–256) | — (offset 0 creates or truncates; any other must be the file size, else EINVAL) |
| 0x55 | FS_REMOVE | path | — (a file or an empty directory) |
| 0x56 | FS_MKDIR | path | — |
| 0x57 | FS_RENAME | old path, NUL, new path | — (replaces a file at the new path) |
| 0x58 | FS_FORMAT | `FORMAT` (6 B ASCII) | — then the volume is empty and mounted (EINVAL without the word, EBUSY with files open) |
| 0x59 | CPS_READ | kind u8 (1 contact, 2 channel, 3 zone, 4 RX group), first u16 | count u8, then per record present u8 and the record (39, 94, 34 + 64 × i32, 1 + 32 × u32 B); RX groups ENOTSUP without DMR |
| 0x5A | FS_UNMOUNT | — | — the log is flushed and the volume unmounted (ENODEV if none) |

Command ranges, one per module, so that work on separate branches does not
collide: 0x01–0x0F radio control (0x0B and up taken on the main branch, e.g.
the stack report), 0x10–0x1F messages and data, 0x20–0x2F keys, screen and
audio, 0x30–0x3F NVM, **0x50–0x5F file system**; 0x40–0x4F are events only.
The full allocation is in 3.3a.

Notes:

- SET_FREQ, SET_MODE, SET_DMR and SET_POWER edit the active channel or VFO
  and ask the UI to reconfigure the radio. Switching to DMR or DMR2 from
  another mode applies the DMR defaults; switching to FM clears the tones.
- SEND_SMS with transport 4 (DMR, text ≤ 64) needs the channel in DMR or
  DMR2 (EPERM). Transports 5, 6, 7 (CW, Hell, DTMF, text ≤ 52, destination
  ignored) switch to the CW mode for the transmission, then back; DTMF
  accepts only DTMF digits (EINVAL). Transport 13 (mesh, text ≤ 32, a DMR ID
  or 16777215 for all) needs a DMR ID set (EADDRNOTAVAIL). Other transports
  answer ENOTSUP.
- SEND_DMR_DATA and SEND_DMR_BURSTS need the channel in DMR or DMR2
  (EPERM). One packet at a time: EBUSY until `DMR_TX_DONE`.
- Flags of a DMR data packet, sent or received: bit 0 group, bit 1 confirmed
  (not with group, EINVAL), bits 2-3 the rate of its blocks: 0 rate 1/2,
  1 rate 3/4, 2 rate 1. For a confirmed packet `DMR_TX_DONE` comes when the
  other radio has it (0), refused it (EACCES), got it damaged each time
  (EIO) or never answered (ETIMEDOUT, after 4 tries). Firmware before
  2026-12-30 reads only bit 0 and sends everything unconfirmed at rate 1/2.
- NVM areas are the radio's NVM table (`interfaces/nvmem.h`), in its order;
  offsets are from the start of the area, and reads and writes past its end
  answer EINVAL. An area with the erase flag must be erased (one erase unit
  per command, up to 0.4 s for a 4 kB sector: Winbond W25Q128FV datasheet,
  AC electrical characteristics, tSE) before it is written.
- SSTV status (16 B, also in the SSTV event): flags u8 (bit 0 the picture is
  on the screen, bit 1 still receiving, bit 2 the last VIS code is a known
  mode), VIS u8, pictures since boot u16, rows received u16, last row u16,
  mode 8 B (null padded, e.g. `M1`, `PD120`). ROW reads the picture back
  from the framebuffer, so it is the picture only while bit 0 is set:
  `rtxctl.py sstv-save picture.png [--wait]` refuses otherwise unless
  `--force`. `rtxctl.py sstv-status`, `rtxctl.py sstv-settings [--speaker
  on|off] [--source card|screen]`.
- C6000 (M9, `docs/specs/digital-on-stock.md`): STATUS and the options are
  in builds with `CONFIG_M17_CHIP` or `CONFIG_YSF_CHIP`, stock or mod; the
  deviations in every MD-UV3x0 build and the emulator
  (`CONFIG_DEVIATION_SETTINGS`), for M17 (3), YSF (11) and DMR (2).
  SET_DEVIATION and SET_OPTIONS write the menu settings (`settings_t`),
  saved as any setting, and reconfigure the radio at once; a path change
  waits for the end of a TX. GET_DEVIATION gives, through the modem, the
  values for the current TX frequency, from the DMR calibration scaled from
  1944 Hz (`docs/hardware-facts.md` section 4). The options are debug
  settings: path 0 MCU, 1 HR_C6000 (selectable u8 0: the modem is the only
  path, stock radios); idle 0 +1/-1, 1 +1, 2 -1, 3 +3/-3; dibits 0 ETSI, 1
  binary, 2 Gray, 3 ETSI swapped; timeout 0 200 ms, 1 100, 2 400, 3 800.
- File system commands (`core/hostlink_fs.c`, only where `CONFIG_FLASH_FS`
  is set, today the emulator; elsewhere they answer ENOTSUP): paths are
  absolute, up to 127 bytes, names up to 63, no NUL. Every command opens and
  closes what it uses. All answer ENODEV without a mounted volume (FORMAT
  excepted); WRITE, REMOVE, MKDIR, RENAME and FORMAT answer EBUSY while
  transmitting. A change may erase blocks: the PC waits 5 s for them.
- PTT keys DMR and DMR2 only; the PC's audio replaces the microphone (silence
  if the PC is late). It is released `HOSTLINK_PTT_HOLD_MS` (2 s) after the
  last PTT command or audio frame: send PTT every second while holding.

**SCOPE operations** (band scope, `core/hostlink_scope.h`; ENOTSUP without
`CONFIG_BAND_SCOPE`):

| Op | Name | Payload after op | Response |
|---|---|---|---|
| 0 | GET | — | scope state, see 3.5 |
| 1 | START | centre u32 Hz (0 or none: the channel's RX) | — (ERANGE outside the bands) |
| 2 | STOP | — | — |
| 3 | SET | step index u8 (0–6), bins index u8 (0–2), waterfall u8, then optionally wrap u8, settle index u8 (0–3), keep first u8, decay index u8 (0–3), range index u8 (0–3) | — (ERANGE beyond) |
| 4 | LISTEN | frequency u32 Hz, 0: sweep again | — (EPERM if closed, ERANGE outside the bands) |
| 5 | READ | — | the last full sweep, see 3.5 (ENOENT before the first) |
| 6 | EVENTS | on u8, optionally period u16 ms (50–60000, 0: 200) | — (ERANGE beyond) |

**FOX_HUNT operations** (`core/hostlink_foxhunt.h`; ENOTSUP without
`CONFIG_FOX_HUNT`):

| Op | Name | Payload after op | Response |
|---|---|---|---|
| 0 | GET | — | fox hunt state, see 3.5 |
| 1 | START | — | — (open: forgets the maximum) |
| 2 | STOP | — | — |
| 3 | RESET | — | — forgets the maximum |
| 4 | SET | beep u8, pitch range index u8 (0–2), then optionally volume index u8 (0–4), top index u8 (0–3), beep period index u8 (0–3) | — (ERANGE beyond) |
| 5 | EVENTS | on u8, optionally period u16 ms (100–60000, 0: 600) | — (ERANGE beyond) |

- START and STOP open and close the screen, as the menu does; the UI carries
  them out after the response. One request at a time: EBUSY until the UI
  has taken the previous one (a 100 ms tick at most). Opening the scope
  closes the fox hunt and the other way round. STOP of a closed screen does
  nothing.
- SET changes the settings whether the screen is open or not. SET of an
  open scope restarts the sweep with the new geometry.
- SET with only the first fields leaves the others as they are.
- Scope steps: 5, 6.25, 10, 12.5, 25, 50, 100 kHz; bins: 32, 64, 128;
  settle: 500, 250, 1000, 2000 µs; peak decay: 1, 2, 4 dB a sweep, hold;
  bar top: −47, −37, −57, −67 dBm. Wrap 0 leaves the bins past the band
  edge unmeasured, 1 moves them on to the other band (one band: its other
  edge). Keep first 0 drops the first RSSI reading after each retune.
- Fox hunt pitch ranges: 400–1600, 600–2400, 300–3000 Hz; volume: the
  speaker's, 25, 50, 75, 100 % (a knob position, used while a beep plays);
  top: −40, −30, −50, −60 dBm; beep period: 600, 300, 1000, 1500 ms.
- The scope never transmits: PTT on the radio closes it first. The fox hunt
  is receive only too.

SCAN operations (`core/hostlink_scan.h`); channels are indexes from 0,
times in ms, frequencies in Hz:

| Op | Name | Payload | Response after status |
|---|---|---|---|
| 0x00 | STATUS | — | scan status (14 B, below) |
| 0x01 | START | list u8 (0 channels, 1 VFO); VFO only: lower u32, upper u32 (both 0: the band) | — (EPERM off that list's main screen, EBUSY in TX or while scanning, ERANGE edge out of band) |
| 0x02 | STOP | — | — as ESC (EPERM if no scan) |
| 0x03 | DELETE | — | — nuisance delete, as `*` (EPERM if no scan) |
| 0x04 | SKIP_GET | channel u16 | skip u8 |
| 0x05 | SKIP_SET | channel u16, skip u8 | — (ENOSPC: 32 channels marked) |
| 0x06 | SKIP_CLEAR | — | — |
| 0x07 | SETTINGS_GET | — | resume u8 (0 carrier, 1 time, 2 never), PTT u8 (0 start, 1 stay), hang u16, dwell u16, lower u32, upper u32, guard u16, listen FM, FM with tone, DMR, M17, YSF 5 × u16, priority on a stop u8 (27 B) |
| 0x08 | SETTINGS_SET | as SETTINGS_GET's response | — (ERANGE: hang 500–10000, dwell 1000–25000 in 100 ms steps, guard 20–300 and listen 20–1000 in 10 ms steps, edges 0 or in band) |
| 0x09 | PRIORITY_GET | — | channel u16 (0xFFFF none), interval u8 s |
| 0x0A | PRIORITY_SET | channel u16 (0xFFFF none), interval u8 (1–30 s) | — (ERANGE) |

Scan status, `<BBIHIBB`: state u8 (0 idle, 1 seeking, 2 stopped), flags
u8 (bit 0 VFO list, bit 1 on the priority channel, bit 2 idle and a
channel scan can start, bit 3 idle and a VFO scan can start), position
u32, channel u16 (0xFFFF in a VFO scan), RX frequency u32, deleted u8,
channels marked to skip u8. START, STOP and DELETE are run by the UI
within 25 ms; read STATUS or wait for the SCAN event to see the result.

### 3.4 Events

| Code | Event | Mask bit | Payload |
|---|---|---|---|
| 0x40 | MESSAGE | 0x01 | transport u8, source u32, destination u32, text |
| 0x41 | DMR_DATA | 0x02 | source u32, destination u32, SAP u8, flags u8, data |
| 0x42 | DMR_TX_DONE | always | status i8 |
| 0x43 | SPY | 0x04 | direction u8, kind u8, source u32, destination u32, FID u8, info u8, frame |
| 0x44 | SCREEN | 0x08 | see 3.5 |
| 0x45 | AUDIO | 0x10 | 160 × s16, 8 kHz |
| 0x46 | SCAN | 0x20 | scan status (3.3), when the scan stops, resumes or ends |
| 0x47 | SCOPE | SCOPE op 6 | a new full sweep, as SCOPE READ; at most one per period (200 ms) |
| 0x48 | FOX_HUNT | FOX_HUNT op 5 | fox hunt state, as FOX_HUNT GET; every period (600 ms) while open |
| 0x49 | SSTV | always | kind u8 (0 picture start, 1 end), SSTV status (3.3) |
| 0x4A | LOG | LOG op 5 | appended since boot u32, then the newest record (32 B); a burst sends only the newest, read the rest with LOG READ |
| 0x4B | DUAL_WATCH | 0x40 | change u8 (0 side shown, 1 holding the other side, 2 back home, 3 signal heard on the other side, 4 on/off or settings), then the DUAL_WATCH STATUS layout |
| 0x4C | C6000 | 0x80 | the C6000 STATUS payload, when a symbol TX or an FM copy starts or ends, or the copy restarts |
| 0x4E | KISS | KISS START | a received AX.25 UI frame as KISS port 0 carries it (no flags, no FCS); 2 queued, then dropped and counted |

- MESSAGE covers every messenger transport, not only DMR.
- DMR_DATA gives packets with compressed UDP headers (SAP 3) with full ones,
  as SAP 4.
- DMR_DATA forwards every packet received on the timeslot and colour code;
  the PC filters by destination.
- Queues are short (2 packets, 24 spy frames, 4 audio frames); overflow drops.
- `SET_EVENTS` empties the queues and makes the next screen update complete.
  A failed write (no reader) sets the mask to 0.
- SSTV is sent whatever the mask, as DMR_TX_DONE is: pictures are minutes
  apart, and SSTV then needs none of the mask's three free bits (decided
  2026-12-24).
- SCOPE, FOX_HUNT and LOG events are switched on by their own EVENTS operation,
  not by a mask bit. `SET_EVENTS` with 0, and a failed write, switch them
  off as well.

### 3.5 Layouts

C6000 STATUS (26 bytes): modes u8 (bit 0 M17, bit 1 YSF through the
modem), state u8 (bit 0 symbol TX, bit 1 PA allowed, bit 2 FM copy), then
u32 each, since boot: symbol transmissions ended, data slots sent, idle slots
for lack of data, transmissions ended by a missing timeslot interrupt, FM
copy halves read, FM copy restarts after a stall.

**STATUS response** (42 bytes after the status, `<BBIIhIBIBBIBIB` then
`<hbbb` and `<i`; firmware before the dBm squelch sends only the first 33,
before the converter offset 38):

| Field | Type | |
|---|---|---|
| mode | u8 | 3.6 |
| state | u8 | 0 off, 1 RX, 2 TX |
| RX, TX frequency | u32, u32 | Hz |
| RSSI | i16 | dBm |
| power | u32 | mW |
| bandwidth | u8 | 0 12.5 kHz, 1 25 kHz |
| DMR own ID | u32 | 0 on radios without DMR |
| colour code, timeslot | u8, u8 | |
| destination | u32 | talkgroup or ID |
| call active | u8 | a DMR call is received |
| caller | u32 | its source ID |
| events | u8 | mask enabled |
| raw RSSI | i16 | dBm, before the band offset |
| squelch | i8 | dBm (used with `CONFIG_RSSI_CAL`) |
| offset VHF, UHF | i8, i8 | dB, added to the reading below / from 300 MHz |
| converter | i32 | 100 Hz; the radio shows the tuned frequencies plus this, 0 without a converter (docs/specs/converter.md). All commands take tuned frequencies |

**SCOPE GET response** (29 bytes, `<BBIIBBBIB` then `<BBHBBBBbH`; firmware
before the variants sends the first 18): open u8, listening u8, centre u32
Hz, listened (or centre) frequency u32 Hz, step index u8, bins index u8,
waterfall u8, step u32 Hz, bins u8; then wrap u8, settle index u8, settle
u16 µs, keep first u8, decay index u8, decay u8 dB (0 hold), range index
u8, bar top i8 dBm, event period u16 ms.

**Sweep** (SCOPE READ and the SCOPE event, 13 bytes then the levels,
`<IIIB`): sweep number u32, first bin u32 Hz, step u32 Hz, bins u8, then one
i8 per bin, dBm after the band offset; −128 marks a bin outside the radio's
bands. Then (`<BBi`, absent before the variants) wrap bin u8, below u8,
wrap i32 Hz. Bin i is at first + i × step, plus wrap if wrap is not 0 and
either below is 0 and i ≥ wrap bin, or below is 1 and i < wrap bin; the
centre is bin bins / 2.

**FOX_HUNT GET response** (39 bytes, `<BBBhbHHHBhBiiIH` then `<BBBbBHH`;
firmware before the variants sends the first 30):

| Field | Type | |
|---|---|---|
| open | u8 | the screen is shown |
| beep | u8 | setting |
| pitch range | u8 | index |
| level | i16 | dBm now |
| squelch | i8 | dBm, the beep is silent below it |
| pitch | u16 | Hz now, 0 below the squelch |
| low, high | u16, u16 | Hz, the range |
| has maximum | u8 | |
| maximum | i16 | dBm |
| has position | u8 | a GPS fix at the maximum |
| latitude, longitude | i32, i32 | microdegrees, of the maximum |
| distance | u32 | m from here to the maximum, 0xFFFFFFFF without both fixes |
| bearing | u16 | degrees, 0xFFFF without both fixes |
| volume index, volume | u8, u8 | %, 0 the speaker volume |
| top index, top | u8, i8 | dBm of the highest pitch |
| period index, period | u8, u16 | ms between beeps |
| event period | u16 | ms between FOX_HUNT events |

**SONDE** (41 bytes, `<I8sHBBBiiihHHIH`): age u32 ms, serial number 8 B,
frame number u16, flags u8 (bit 0 has a position, 1 encrypted, 2 in flight,
3 falling, 4 and 5 the make: 0 RS41, 1 DFM), satellites u8, battery u8 (0.1 V, 0 not told), latitude i32, longitude i32
(microdegrees), height i32 m, climb i16 cm/s, ground speed u16 cm/s, its
direction u16, distance from the radio u32 m (0xFFFFFFFF without both
positions), direction to it u16 degrees (0xFFFF likewise).

**DUAL_WATCH STATUS** (24 bytes, `<BBBBBBHHBHIIBH`, before the full watch 22): side shown u8 (0 A,
1 B), dual watch on u8, mode u8 (0 switch, 1 stay), receiver on the other
side u8, last change u8 (as the event), changes counted u8, quiet time u16
ms, interval u16 ms, then the other side: memory channel u8, channel index
u16, RX u32 Hz, TX u32 Hz, mode u8 (3.6); then the channel of the scan list
tuned now or heard last u16 (from 1, 0 none).

**DUAL_WATCH GET / SET** (12 bytes, `<BBHHHHBB`): on u8, mode u8, quiet
time u16 ms, interval u16 ms, hold time u16 ms (switch mode, after the
signal drops), settling time u16 ms (after a retune), alert u8 (stay mode:
0 once per signal, 1 every peek, 2 never), PTT while holding u8 (0 on the
side shown, 1 on the side heard). Quiet, interval and hold are 500–10000 in
steps of 100, settling 30–500 in steps of 10 (ERANGE outside); SET of 6
bytes keeps the last four. SELECT takes effect once the radio is on a main
screen.

**SCREEN event:** format u8, width u16, height u16, first row u16, rows u8,
then the rows:

- format 0, RGB565 run length: runs of count u8 (1–255), pixel u16
  (red bits 11–15, green 5–10, blue 0–4) until the row is full;
- format 1, monochrome: width / 8 bytes per row, pixel x in bit x % 8.

Only rows whose CRC changed are sent, at most 10 updates a second.

**SPY event:** direction 0 RX, 1 TX; kind 0 voice frame (9 bytes, AMBE+2 or
DMR2), 1 data burst (12 bytes, info = data type 6 or 7, bit 7 set if the
chip flagged a bad CRC). Source and destination come from the call's link
control, or the data header.

### 3.6 Values

**Modes** (`enum opmode`): 1 FM, 2 DMR, 3 M17, 4 RTTY, 5 POCSAG, 6 OOK,
7 APRS, 8 CW, 9 SSTV, 10 DMR2, 13 SONDE; 12 SCOPE is reported by STATUS only, the
SCOPE command opens it. Modes not built for the radio answer EINVAL.

**Transports** (`enum sms_transport`): 1 RTTY, 2 POCSAG, 3 APRS, 4 DMR, 5 CW,
6 Hell, 7 DTMF, 8 M17, 9-12 DMR Standard, ETSI, Hytera, Defined, 13 mesh, 14
weather alert (received only), 15 5-tone call, 16 DSC, a call of a ship
(received only), 17 406 MHz distress beacon (received only), 18
FLEX page (received only).

**Keys** (`enum key`, bit masks): 0–9 bits 0–9, `*` 10, `#` 11, ENTER 12,
ESC 13, UP 14, DOWN 15, LEFT 16, RIGHT 17, MONI 18, F1–F6 19–24, VOLUP 25,
VOLDOWN 26.

**SAPs** (`enum dmrSap`): 0 UDT, 2 TCP/IP header compression, 3 UDP/IP
header compression, 4 IP, 5 ARP, 9 proprietary, 10 short data. Text messages
and `tun` use 4; `file-send` uses 9.

**Addresses:** radio N is IPv4 12.N, as Motorola radios and BrandMeister use.

---

## 4. Channel programming

### 4.1 Where channels live

The MD-UV3x0 keeps the TYT codeplug format in its SPI flash: channels,
contacts (talkgroups), zones and RX group lists, as written by the TYT CPS or
other CPS tools. OpenRTX reads them (`platform/drivers/CPS/cps_io_native_MDUV3x0.c`).
`scripts/rtxc_editor.py` edits the OpenRTX `.rtxc` format used by the Linux
emulator and other radios; it does not talk to the MD-UV3x0.

| What | Where it is set |
|---|---|
| Channels: frequencies, mode, power, bandwidth, RX only, name | CPS, or the radio's channel editor |
| DMR colour code and timeslot | CPS; on the radio, Macro Menu keys 1–3 |
| Talkgroup of a DMR channel | CPS (the channel's contact); TG 9 when none |
| Contacts, zones, RX groups | CPS only |
| DMR ID, talkgroup filter, any colour code | Radio: Settings → DMR |
| Live: frequency, mode, colour code, timeslot, power | Host link |

### 4.2 On the radio

Channels → select a channel → **F1: Edit Channel** (`CONFIG_CPS_EDIT`):

```text
Edit Channel
|-- Name
|-- Mode (FM / DMR / DMR2)
|-- RX Frequency
|-- TX Frequency
|-- TX Power
|-- Bandwidth
|-- RX Only
`-- Save Channel (writes flash)
```

Switching the mode to DMR or DMR2 from FM sets colour code 1 and timeslot 1;
DMR ↔ DMR2 keeps them. Save writes the existing record only: it does not
create or delete channels, or edit contacts and zones. On the main screen,
Macro Menu key 1 toggles the timeslot and keys 2 and 3 step the colour code.
The write path has not been tested on a radio: back up the codeplug first.

DMR2 channels are stored with mode value 3. The stock TYT CPS and firmware
do not know it, and may hide or reject such channels.

### 4.3 Over USB

The host link changes the **active** channel, not the codeplug:

- **VFO:** changes are saved with the VFO about 2 s later, as keypad changes
  are, and survive a power cycle.
- **Memory channel:** changes last until you change channel. To keep them,
  use the channel editor, or set up the VFO and save it as you would on the
  keypad.

A typical session:

```sh
scripts/rtxctl.py key esc                   # main screen
scripts/rtxctl.py mode dmr2
scripts/rtxctl.py freq 438.800 430.200
scripts/rtxctl.py dmr --cc 1 --ts 2
scripts/rtxctl.py power 2500
scripts/rtxctl.py status
```

With a mounted volume, `rtxctl.py config export` exports the codeplug to
CSV, and `rtxctl.py config import` imports edited files. Settings and VFOs
are edited through `rtxctl.py config` and `/config/settings.ini`; see
[configuration files](docs/specs/config-files.md). `CPS_READ` also reads
codeplug records for export. The proposed binary store commands 0x70-0x74
are not implemented. Back up before importing; the write path has not been
tested on a radio.

---

## 5. Status and limits

| Feature | Builds | Unit tests | Emulator | Radio |
|---|---|---|---|---|
| DMR2 voice | Yes | Yes | — (no DMR) | Untested |
| DMR2 FID flag, muting | Yes | — | — | Untested |
| DMR SMS (TMS) | Yes | Yes | — | Untested |
| DMR SMS (DMR Standard, ETSI, Hytera, defined) | Yes | Yes | — | Untested |
| DMR position reports (LRRP) | Yes | Yes | — | Untested |
| DMR data, IP, files, raw bursts | Yes | Packet layer | — | Untested |
| Host link control, keys, screen | Yes | Framing | **Tested** | Untested |
| Spy, digital audio, PC PTT | Yes | — | — | Untested |
| Debug text sharing the port | Yes | PC split | — | Untested |
| Messenger transport list | Yes | — | — | Untested |
| Hellschreiber, DTMF | Yes | Yes | — | Untested |
| Files, log (`CONFIG_FLASH_FS`) | Linux only | Yes | **Tested** | Not enabled |

Known limits:

- HR_C6000 data bursts: the burst type encoding is inferred, not verified.
- DMR2 has no FEC on the Codec2 bits: less range than DMR.
- BrandMeister: routing should work (it ignores the FID); its AMBE features
  (Hoseline, cross-mode bridges) turn DMR2 into noise. Untested.
- DMR messages: private only, sent with full IPv4 headers (SAP 4); compressed ones
  (SAP 3) are read too.
- Audio streaming only in DMR and DMR2: FM audio never reaches the MCU on a
  stock MD-UV3x0.
- One program on the port at a time.
- The talkgroup cannot be set over the host link.

References used: ETSI TS 102 361-1/-2/-3; MMDVMHost (FID handling), SDRTrunk
(FID list), DSD-FME and ok-dmrlib (TMS and LRRP formats, test vectors),
RadioFoundry (the LRRP report BrandMeister takes), dmrgo and the hbnet notes
(the other text formats, test vectors). No code was
copied from them; see `MDUV380_LICENSING.md`.
