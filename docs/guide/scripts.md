<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Scripts on the radio

[Back to the guide](README.md)

A script is a small text file with orders for the radio. It runs on the radio in
the background, on any screen and without a PC. Up to three run at once.

You need no programming experience for the examples below. Copy one, change the
numbers, load it.

## Load and start

A script is the file `/scripts/NAME.rtx`. The name has up to 23 characters.

From the PC:

```
scripts/rtxctl.py script put scripts/examples/automation/msglog.rtx
scripts/rtxctl.py script start msglog
scripts/rtxctl.py script ls
scripts/rtxctl.py script stop msglog
```

`script put` also checks it. A mistake is reported with its line. You can also
copy the file with [USB Files](files.md#with-a-pc-as-a-drive), or write it on
the radio with **Files > New file**.

On the radio, **Menu > Tools > Scripts**:

| Key | Action |
|---|---|
| Enter | start or stop |
| `*` | start this script at power-on, or not |
| `#` | show the end of its log |
| last row | settings |

The list is empty until you load a script. The firmware brings none.

## Safety

| Setting in Tools > Scripts > Settings | As delivered |
|---|---|
| At power-on | off |
| May transmit | off |
| Longest TX | 10 s for each transmission |
| Share | 5 % of the time |
| From MHz, To MHz | 433.05 to 434.79 MHz |

- A script cannot transmit until you allow it. Then the radio watches the time,
  the share and the frequency, and ends a transmission that breaks a limit.
- You are responsible for what a script sends, also when you are not there.
- Scripts can never press keys, write files (except their own log), change the
  PIN or the codeplug, format the flash or start the
  bootloader.
- A received text is only a value. It is never run as a command.
- **Stop everything**: hold any key while switching the radio on. No script
  starts then.
- If the radio crashes within a minute after scripts started, none starts at the
  next power-on. The screen says "Off after a crash". Start one by hand or use
  `rtxctl.py script clear`.

## Examples

These files are in `scripts/examples/automation/`. More to try, with games and
background scripts, comes with [the demo](demo.md).

### Keep a log of all messages

```
ON message
LOG $event.kind from $event.from to $event.to at $event.rssi dBm: $event.text
END
```

`ON message` means: each time a message arrives, do the lines up to `END`. Words
with `$` are replaced by values. The log is `/scripts/log/msglog.log`. Read it
with:

```
scripts/rtxctl.py script log msglog
```

### Tell me about certain messages

```
ON message WHERE $event.text CONTAINS "urgent"
NOTIFY $event.from: $event.text
BEEP 1200 300
LED 5
END
```

`WHERE` limits it to messages with the word "urgent". `NOTIFY` writes on the
screen for five seconds. `BEEP` has the tone in Hz and the length in
milliseconds.

### Another channel in the evening

```
AT 08:00
freq 433.500
mode fm
NOTIFY Day channel
END

AT 20:00
freq 433.450
mode m17
NOTIFY Night channel
END

EVERY 3600
LOG battery $charge %, $battery mV
END
```

`AT` is the local time of the radio's clock. `EVERY` counts in seconds. The file
`schedule.rtx` has these lines. On an unmodified radio change `m17` to `dmr`.

### Scan and record

```
scan start mem
LOOP
WAIT scan WHERE $event.value == 2
LOG signal at $event.freq Hz, $event.rssi dBm
IF rec start
WAIT signal_end TIMEOUT 60
TRY rec stop
END
END
```

`WAIT` stops here until the event comes. Value 2 means the scan stopped on a
signal. `TRY` goes on even if the command fails.

### Answer a message (transmits)

```
SET last = -600
ON message WHERE $event.kind == "dmr" AND $uptime - $last >= 600
SET last = $uptime
IF sms $event.from "Away. Battery $charge %"
LOG answered $event.from
ELSE
LOG no answer to $event.from: $error
END
END
```

It answers a DMR text at most once in ten minutes. Without this limit two radios
with the same script would answer each other for ever. It needs **May transmit**
and a frequency inside the limits.

### Three more

`notify.rtx` also reports calls that ended. `received.rtx` tells
of files and SSTV pictures, and logs data packets. `powerknob.rtx` logs when the knob is
turned off and on. That is of use with [standby](standby-and-log.md).

## The language in short

One order a line, up to 159 characters. `#` starts a comment line. Keywords are
in capitals.

| Line | Meaning |
|---|---|
| `SET x = 5` | keep a value |
| `IF (...)`, `ELIF`, `ELSE`, `END` | choose. `IF command` is true when the command worked |
| `WHILE (...)` ... `END` | repeat while true |
| `LOOP 5` ... `END` | repeat, without a number for ever |
| `BREAK`, `CONTINUE` | leave or repeat the loop |
| `FUNCTION f a` ... `END`, `CALL f 1` | your own order |
| `DELAY 2.5` | wait, in seconds |
| `WAIT event TIMEOUT 10 WHERE ...` | wait for an event. `$ok` is 0 after the timeout |
| `ON event WHERE ...` ... `END` | at every such event |
| `EVERY 60` ... `END`, `AT 08:00` ... `END` | by the clock |
| `TRY command` | do not stop the script when it fails |
| `ECHO`, `LOG`, `NOTIFY` | to the PC, to the log, to the screen |
| `BEEP 1000 200`, `LED 5` | tone, light |
| `STOP` | end |

A command that fails ends the script, except after `TRY` or in `IF`.

### Values

`$rssi $freq $txfreq $mode $power $channel $volume $charge $battery $tx $scan
$uptime $hour $minute $second $day $month $year $weekday $fix $lat $lon
$altitude $speed $sats $heap $ok $error`

- `$battery` is in mV, `$charge` in percent, `$lat` and `$lon` in millionths of a
  degree.
- `$setting.NAME` is any [setting](settings.md) except the PIN and the network
  password.
- `$event.name .text .from .to .freq .rssi .kind .value` describe the last event.
- Compare with `== != < <= > >= CONTAINS STARTS`, join with `AND OR NOT`,
  calculate with `+ - * / %`. Numbers are whole numbers.

### Events

| Event | When |
|---|---|
| `message` | a text arrived. `kind` is the mode |
| `signal`, `signal_end` | the squelch opens, closes |
| `call`, `call_end` | a digital call |
| `caller` | an ID heard in FM |
| `tx`, `tx_end` | the radio transmits |
| `aprs` | a station heard |
| `over` | a reception ended and is in the event log: `$event.value` its length in tenths of a second, `$event.rssi` its strongest level, `$event.text` the [report](more-tools.md#over-reports) |
| `channel` | frequency, mode or channel changed |
| `scan` | value 0 ended, 1 seeking, 2 stopped on a signal |
| `dual` | dual watch |
| `record` | the recorder |
| `battery` | the charge changed |
| `gps_fix`, `gps_lost` | position found, lost |
| `ook` | a remote or sensor heard in the mode OOK: `$event.kind`, `$event.from` (its ID), `$event.text`, `$event.value` (tenths of a degree) |
| `file` | a file from or to another radio ended. `$event.kind` is `received` or `sent`, `$event.text` the file, `$event.value` 0 or the error |
| `picture` | a received SSTV picture was saved (SSTV Save on): `$event.text` is the file, `$event.kind` the mode |
| `data` | a data packet of DMR or M17 that is no text: `$event.value` bytes, the first 33 as hexadecimal digits in `$event.text` |
| `key` | a key. Value 1 is a long press |
| `power_off`, `power_on` | the switch of the volume knob |
| `standby` | value 1 the radio went dark, 0 it is lit again, 2 it goes off in 5 minutes |
| `any` | all of these |

### Commands

Without transmitting: `ping`, `freq RX [TX]`, `mode`, `power`, `bandwidth`,
`squelch`, `dmr CC TS`, `dmr-call`, `channel N`, `scan start mem|vfo`,
`scan stop`, `scan delete`, `dual a|b|on|off`, `scope start|stop`,
`fox start|stop`, `rec start [--mic]|stop|pause|play FILE`,
`config set NAME=VALUE`, `xfer-cancel`, `profile NAME`.

Transmitting: `sms ID TEXT`, `aprs`, `m17`, `pocsag`, `rtty`, `cw`, `hell`,
`dtmf`, `selcall`, `ptt SECONDS`, `rec send FILE`, `sstv-send PATH`, `xfer-send ID PATH`.

`config set` accepts only harmless settings, for example those of the display,
the squelch, the scan, the scope and the recorder. `profile` switches to a
[settings profile](features.md), but leaves out what the radio marks with `!`.

## Command files on the PC

`rtxctl.py run FILE` reads a similar file but runs it on the PC while the radio
is connected. It has fewer keywords (DELAY, LOOP, IF, ELSE, END, ECHO, STOP). An
example is `scripts/examples/rtxctl/memo_test.txt`.

## What was tried

On an MD-UV390 Plus: loading, starting, stopping, logs, refused commands, the end
of a too long transmission in FM, the start at power-on, and endless scripts
beside FM, DMR, M17 and System Fusion. Not tried: the key held at power-on, the
end of a too long transmission in other modes, NOTIFY, BEEP and LED seen and
heard by a person.

All details: [automation.md](../specs/automation.md).
