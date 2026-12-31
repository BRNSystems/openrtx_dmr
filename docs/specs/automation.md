<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Automation: scripts on the radio

Scripts run on the radio itself, in the background, whatever screen is
shown and without a PC. The PC tool only copies, starts and watches them.
Language and engine are our own; nothing is imported.

## Behaviour

A script is a text file `/scripts/NAME.rtx`, NAME up to 23 characters. The
radio compiles it to bytecode in RAM when it starts; a syntax error is
reported with its line before anything runs. Up to 3 scripts run at once.

### Language

One statement a line, up to 159 characters. `#` starts a comment line.
Keywords are upper case, commands lower case with the names of
`rtxctl.py`. The command files of `rtxctl.py run` (DELAY, LOOP, IF, ELSE,
END, ECHO, STOP) are a subset of the language, as far as the radio has
their commands.

| Statement | Meaning |
|---|---|
| `SET x = expr` | assign a variable |
| `IF (expr)` or `IF command`, `ELIF`, `ELSE`, `END` | choose; a command counts as true when it succeeded |
| `WHILE (expr)` ... `END` | repeat while true |
| `LOOP [n]` ... `END` | repeat n times, without n for ever |
| `BREAK`, `CONTINUE` | leave or repeat the innermost loop |
| `FUNCTION f a b` ... `END`, `CALL f 1 2`, `RETURN` | defined before its use, top level only |
| `DELAY s` | wait, decimals allowed, or `(expr)` |
| `WAIT event [TIMEOUT s] [WHERE expr]` | wait for an event; `$ok` is 0 after a timeout |
| `ON event [WHERE expr]` ... `END` | run the block at each such event |
| `EVERY s` ... `END`, `AT HH:MM` ... `END` | run the block by the clock, local time |
| `TRY command` | as the command, but a failure does not stop the script |
| `ECHO`, `LOG`, `NOTIFY` text | to the output, the script's log file, the screen |
| `BEEP [Hz [ms]]`, `LED [s]` | signal the user |
| `STOP` | end the script |

A command that fails stops the script with an error, except in `IF` and
after `TRY`; `$ok` and `$error` hold its result. ON, EVERY and AT stand at
the top level and take effect when reached; the script then stays running
after its last line. One block runs at a time, between the statements of the
main program while that waits, or after it ended. WAIT sees only events
after it started; ON sees all, unless more than 4 pile up.

Expressions have integers (32 bit), texts (up to 66 characters) and
`OR AND NOT == != < <= > >= CONTAINS STARTS + - * / %` with parentheses.
`+` joins when a side is a text. Two numbers, also written as text, compare
as numbers, anything else as text; CONTAINS and STARTS ignore the case.

`$name` stands for a value in expressions and in the words of a statement;
`$$` is a dollar sign. A word `(expr)` is computed. A value is always one
word and is never parsed again: what a message contains cannot become a
statement, a command or another argument.

- Radio: `$rssi $freq $txfreq $mode $power $channel $volume $charge
  $battery` (mV) `$tx $scan $uptime` (s) `$hour $minute $second $day $month
  $year $weekday $fix $lat $lon` (microdegrees) `$altitude $speed $sats
  $heap $ok $error`
- `$setting.NAME`: a setting by its name in settings.ini, except the PIN.
- `$form.NAME`: a value of the request, in the scripts that write
  [web pages](net-services.md); "" elsewhere.
- `$event.name .text .from .to .freq .rssi .kind .value`: the event that
  WAIT or ON took.

### Events

| Event | Fields |
|---|---|
| `message` | text, from, to, kind (rtty, pocsag, aprs, dmr, m17, ...) |
| `signal`, `signal_end` | freq, rssi: squelch or mode activity |
| `over` | from, to, kind, freq, rssi (strongest), value (0.1 s), text: a reception in the event log |
| `call`, `call_end` | from, to, text (talker alias): digital voice |
| `caller` | text: the MDC1200, FleetSync or 5-tone ID heard in FM |
| `tx`, `tx_end` | freq |
| `aprs` | from, text: a station heard |
| `channel` | freq, kind: frequency, mode or channel changed |
| `scan` | value: 0 ended, 1 seeking, 2 stopped on a signal; freq |
| `dual` | value: enum dualEvent |
| `record` | value: enum recorderState, text: the file |
| `battery` | value: charge in percent, when it changes |
| `gps_fix`, `gps_lost` | |
| `ook` | from, kind, text, value (0.1 degrees C), freq, rssi: heard in the mode OOK |
| `file` | a transfer between radios ended. kind (received, sent), from or to, text: the path of a file received, else the name; value: 0, or a negative errno |
| `picture` | text: the path of a received SSTV picture that was saved, kind: its mode |
| `data` | a data packet that is no text message. kind (dmr, m17, ip), from, to, value: its bytes, text: the first 33 in hexadecimal |
| `key` | text: 0-9 star hash enter esc up down left right moni f1..., value 1 for a long press |
| `power_off`, `power_on` | the power switch of the volume knob |
| `standby` | value: 0 lit, 1 dark, 2 the time limit ends in 5 minutes |

`any` takes every event. Keys still do what they always do, and are not
reported while the PIN is asked. Without a mode that keeps the radio on,
`power_off` comes only moments before the end; the standby mode makes the
pair useful and needs nothing more here.

### Commands

`ping`, `freq RX [TX]` (MHz, or Hz as a whole number from 100000), `mode`,
`power` (mW), `bandwidth 12.5|25`, `squelch` (dBm), `dmr CC TS`,
`dmr-call [ID [private]]`, `channel N`, `scan start mem|vfo`, `scan stop`,
`scan delete`, `dual a|b|on|off`, `scope start [MHz]|stop`,
`fox start|stop`, `rec start [--mic]|stop|pause|play F|send F`,
`config set NAME=VALUE`, `sms ID TEXT`, `rtty`, `pocsag`, `aprs`, `m17`,
`cw`, `hell`, `dtmf`, `selcall`, `ptt SECONDS`, `sstv-send PATH`,
`xfer-send ID PATH`, `xfer-cancel`, `profile NAME`, and `raw HEX...`, any command of the
host link by its bytes. Each becomes a host link command and runs through
the same table as one from the PC.

### Safety

Every command passes one gate, which knows the bytes and not the script:

- **Allowed**: reading, and tuning and controlling the receiver.
- **Transmits**: refused with "access denied" unless the user turned on
  *Scripts may transmit* on the radio (off by default). SEND_SMS,
  SEND_DMR_DATA, SEND_DMR_BURSTS, PTT on, AUDIO, recorder send, SSTV send,
  KISS send, M17 BERT TX, M17 reflector commands, file send and share.
- **Refused always**: everything else, so a command added later is refused
  until someone sorts it. Among them key presses, the bootloader, NVM and
  file writes, format, codeplug import, calibration and KISS start.

`config set` takes only a list of harmless settings; none that transmits
alone, sets a limit, a PIN or a power.

Before each transmission: the channel must not be receive only nor TX be
disabled, no scan may run, and the TX frequency of the channel, of the
other side under dual watch and of the running configuration must lie within
the range set. During it the gate watches the real state of the radio and
ends it when it gets longer than *Longest TX*, uses up *Share of time*, or
is on a frequency out of the range. Share is a bucket: it holds that share
of five minutes and refills at that rate, so ten minutes never hold more
than one and a half times the share. It is kept while no script runs. A
transmission belongs to the scripts if it starts up to 60 s after their
command, or 15 s after another one of theirs (a repeat, the next part of a
file), and the user does not hold the PTT.

`txDisable` and the receive-only flag are only read. The radio enforces them
itself as well.

### Start at power-on

`/scripts/autostart.txt` names the scripts, one a line; the setting *Start
at power-on* switches them all (off by default). They start 5 s after boot,
unless

- a key is held at power-on, or
- `/scripts/.starting` is there. It is written before they start and removed
  after they ran a minute, when they ended, or at a normal switch-off. Left
  behind, the radio died under them. A notice says so, and it stays so until
  the user starts a script or clears it. Removing the battery within that
  minute looks the same.

A script that crashes the radio only after more than a minute is not caught.

### Screen

Tools > Scripts lists the files with their state. ENTER starts or stops,
`*` toggles start at power-on, `#` shows the log's end, and the last row
opens the settings. NOTIFY text covers the bottom of any screen for 5 s and
lights the display. LED blinks both LEDs and gives them back to the mode;
Blackout keeps them dark.

## Interfaces

- `core/script.h`: values, events, the compiler and the machine; needs
  nothing of the radio, all access through `struct script_ops`.
- `core/script_guard.h`: classes of commands, settings allowed, TX limits.
- `core/script_run.h`: jobs, events of the radio, start at power-on; what
  the UI and the host link call.
- `core/script_cmd.h`: command words to host link bytes.
- Host link: `HOSTLINK_CMD_SCRIPT` 0x6E (`core/hostlink_script.h`), and
  `HOSTLINK_CMD_CHANNEL` 0x6F, a memory channel by its number.
- `hostlink_run()`: the command table, for the host link thread only.
- `rtx_ledBlink()`, `rtx_stopTx()`.
- Files: `/scripts/NAME.rtx`, `/scripts/log/NAME.log` and `.old`, 16 KB
  each.

PC: `rtxctl.py script put|ls|check|start|stop|run|output|log|autostart|
rm|clear`. `rtxctl.py run` is unchanged.

## Hardware facts

None new. The engine uses the host link thread: it has the lowest priority,
already runs these commands and file accesses, and its 4 KB stack is sized
for them. A step runs one statement or a few, at most 32 instructions a
script, each 5 ms.

Memory (MD-UV380): 2.0 KB of heap shared by the scripts, 0.4 KB for each,
72 bytes for each of its variables, and its bytecode, a few hundred bytes
as a rule, 3 KB at most. Compiling takes 1.2 KB more for a moment. The
deepest stack is that of `rec send`, 3.0 of 4 KB by `scripts/stack_depth.py`.

## Edge cases

- No memory: the start is refused, the radio goes on. Without a script,
  its screen, a notice or a PC reading the output nothing is allocated.
- The volume is unmounted (USB Files): scripts run on from RAM; LOG lines
  are lost.
- LOG writes at most 4 lines a second, the script waits; nothing is written
  while the radio transmits. Control characters become blanks, so a received
  text cannot look like lines of its own.
- The output keeps the last 256 bytes.
- The clock set forward by more than ten minutes skips AT blocks rather than
  running them all.
- A division by zero, a full call stack (4) or an unknown name stops the
  script with its line.

## Tests

`tests/unit/script.cpp` (compiler and machine), `script_guard.cpp` (every
command and setting, limits), `script_cmd.cpp` (words to bytes). Emulator:
start, stop, events, refused TX, start at power-on, the crash marker.

## Isolation

`CONFIG_SCRIPT`, on the MD-UV3x0 family and Linux; needs `CONFIG_HOSTLINK`,
`CONFIG_FLASH_FS`, `CONFIG_SETTINGS_INI` and `CONFIG_TOOLS`. Commits: core
engine, guard, runner with the host link, rtx, settings, ui, scripts, docs.

## Open

- Tried on an MD-UV390 Plus: logs, refusals, a PTT of 8 s ended at 5 s in FM,
  start at power-on, an endless script beside each mode (heap free with two
  scripts: FM 67, M17 32, DMR 24, YSF 13 KB; host link stack 1.7 of 4 KB).
- Not tried: a key held at power-on, the marker removed at a normal
  switch-off, the end of a transmission over the limit in the other modes.
