<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Comfort: battery, day and night, satellites, power, QR codes, spectrum

Batch E of item 11c of `MDUV380_PLAN.md`. Each part has a `CONFIG_` flag of
its own and is off or changes nothing as delivered. Nothing here transmits.
All settings are in `settings.ini` and on the host link. **Not tested on the
radio.**

## Battery (`CONFIG_BATTERY_LOG`)

`core/battery_log.h`, page Tools > More tools > Battery.

- One reading of voltage and charge each minute. The charge of the last 24 h
  is kept as 96 bytes, one each 15 min, in static memory.
- Time left: the charge used since the start of the discharge, over its time,
  carried on to 0 %. Nothing is said before 20 min and 3 %. The start moves
  along so that at most the last 4 h count: the use of now matters. It is the
  time to 0 % at this rate, not a promise: the charge itself is read from a
  voltage curve.
- The battery was changed or charged when the charge rises 5 % above the
  lowest seen since: a new discharge starts.
- `battery_log` (off): a line per minute in `/log/battery.csv`: time, mV,
  percent. Written ten lines at a time, on a quiet channel if there is
  one within a minute, and at power off. At 256 KB the file
  becomes `battery.old` and a new one starts.

## Day and night theme (`CONFIG_THEME_AUTO`)

`core/theme_auto.h`, colour screens only.

- `night_mode`: off, by the clock, by the sun. At night `night_theme` replaces
  `theme` on the screen; the setting `theme` itself is not changed.
- By the clock: from `night_from` to `night_to`, local hours, also over
  midnight. The same hour twice is never night.
- By the sun: from sunset to sunrise (`core/sun.h`) at the position of
  `core/position.h`. Without a position the hours count.
- With a clock never set it is day.
- Looked at each minute, and at once when a setting changes.

## GPS satellites (`CONFIG_GPS_SKY`)

Key 5 on the GPS screen. The sky with north up, the horizon as the outer ring,
45 degrees as the inner one, a square per satellite in its direction, full if
it is used for the fix; its colour is the signal. Enter changes to a bar per
satellite with its number and signal in dB-Hz, and back. A text gives used /
in view, the best signal and the HDOP.

The parser lost some of them: it read three of the four GSV sentences needed
for up to 16 satellites (its table takes 12), and ignored satellites 31 and 32
in the list of those used. It also emptied the list at the first sentence of
each round, so that satellites came and went on the screen; now the last
sentence clears what is behind it.

## Safe power-on (`CONFIG_SAFE_START`)

`core/safe_start.h`. `safe_start`: off, no TX, quiet, both; for
`safe_start_time` (10 s to 5 min) after power-on.

- No TX: only the PTT key transmits. Beacons, answers, relays, scripts, the
  PC and the VOX do not. `rtxStatus_t.txHeld`, used by
  `rtx_replyDisabled()` and `rtx_voxDisabled()`; it adds to the other
  inhibits and never lifts one.
- Quiet: the volume is at most `safe_start_volume` (10, 25 or 50 %). The knob
  above it does nothing until the time is over. The volume lock is not capped:
  it is a level chosen on purpose.
- The end: the time, or the PTT, which shows that somebody is there.
- The top bar shows the seconds left.

## Power off when idle (`CONFIG_IDLE_OFF`)

`core/idle_off.h`. `idle_off`: off, 10 min to 8 h. Use is a key, the PTT, any
transmission, the volume knob, and data from the PC; with `idle_off_rx` (on)
also a signal received. One minute before, a beep and a line on the screen;
any key ends it. Not while the knob is off: that is standby, with its own
limit. Not while a file is recorded or sent.

It powers down as the knob does, saving the settings, then releases the power
latch, as holding Esc for 3 s does. **Not verified on this radio**: with the
knob on the latch may not cut the supply. Then the radio starts again; leave
the setting off in that case.

## Fox hunt history (`CONFIG_FOX_HISTORY`)

`core/fox_history.h`. `*` on the fox hunt screen shows the level over the
last `fox_history` (1, 5, 15 or 60 min): 128 columns, each the strongest
level in its time, kept on the heap while the screen is open. The squelch is
a line. `fox_log` (off): a line per second in `/log/foxhunt.csv` with time,
frequency, level and position.

## Boot picture (`CONFIG_BOOT_PICTURE`)

`boot_screen` gets a third value, Picture: `/config/boot.bmp`, any BMP the
file browser shows, scaled to the screen. Without the file, or if it is no
picture, the logo is shown. `boot_time`: how long the boot screen stays, 1, 2,
3 or 5 s.

## QR codes (`CONFIG_QR_CODE`)

`core/qr.h`, an encoder of ISO/IEC 18004 (byte mode, versions 1 to 6, mask by
the penalty rules), page Tools > More tools > QR code. Up to 134 bytes.

- The highest error correction that the text allows in the smallest version
  is used.
- Left and Right, `qr_content`: the position as `geo:`, the position as a map
  link, the callsign, the DMR ID, the channel in clear text. A scanner on a
  phone reads it from the screen, nothing is transmitted.
- Black on white in every theme, with the quiet zone of 4 modules.
- The modules are on the heap while the page is open.

## Spectrum of the received audio (`CONFIG_AUDIO_SPECTRUM`)

`core/audio_spectrum.h`, page Tools > More tools > Audio spectrum. Blocks of
256 samples at 8 kHz, Hann window, a radix 2 FFT, 0 to 4 kHz in 128 bins
of 31.25 Hz. The bars are in dB below full scale. The strongest frequency is
given, between the bins. Enter holds the picture. `spectrum_peaks` (on): the
highest values fall slowly.

It is one more listener of the audio FM takes from the receiver for its
decoders (`core/fm_rxid.h`), with the squelch closed too: then it shows what
the receiver gives, noise or nothing. FM only: the other modes read the signal
themselves, there the page says so. A recording or the VOX that has the audio
goes first. About 5 KB on the heap while it is open.

Two more pages show the same audio and share its code:

- **Audio scope**: the block itself, 1, 2 or 4 pixels a sample (Up, Down), from
  the first rise through zero on, so a tone stands still. A line each 4 ms. The
  height follows the signal, the top line gives its peak in percent of full
  scale.
- **Tone counter**: the frequency of a tone to 0.1 Hz. Counted are the periods
  between the first and the last rise through zero of a second, each rise
  interpolated between two samples. A rise counts only after the signal was
  below a quarter of its negative peak, so noise on a tone is not counted. It is
  as exact as the clock the audio is sampled with. It counts the audio, not the
  frequency of a transmitter.
