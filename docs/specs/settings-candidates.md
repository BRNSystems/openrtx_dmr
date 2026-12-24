<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Settings Candidates

Behaviour choices that the code fixes today and that a tester on the
MD-UV390 Plus would want to compare: values recorded as estimates, values
taken from another firmware rather than measured, and decisions with an
open question behind them. Each one becomes a user setting whose default
is today's value, so nothing changes until the user changes it.

Audit of `mduv3x0p` at `14eac7aa` (line numbers from that commit).

## Rules for every setting

- Fields appended at the end of `settings_t`; small values in one bitfield
  byte. The grown block resets saved settings to defaults once, as every
  appended field does on the MDx NVM.
- A value out of range in a loaded block (an erased field) is replaced by
  the default at boot (`state_init()`), so the readers need no checks.
- The UI writes the setting and asks for an rtx sync; the rtx and the
  drivers read the value from `rtxStatus` (or the OpMode from the
  settings, as the data modes already do). No `radio_*` call from the UI.
- Menu labels and values are printed the way the neighbouring entries are
  (literal English, `currentLanguage->on/off`), so no `stringsTable_t`
  entry is needed.
- Host link 0x70 (SETTINGS, "host link completion" branch): each setting
  below has a short name and a range, enough for one table entry each.

## Candidates, by value

| # | Setting (0x70 name) | Today | Where | Values (default first) | Menu |
|---|---|---|---|---|---|
| 1 | `fm_mic_gain` | −3 dB | `radio_UV3x0.cpp:559` | −3 dB; −12 to +12 dB, 3 dB steps | FM → "Mic gain" |
| 2 | `dmr_mic_gain` | step 5 (+3 dB) | `dmr_UV3x0.cpp:102`, `:655` | +3 dB; −12 to +33 dB, 3 dB steps | DMR → "Mic gain" |
| 3 | `sql_hysteresis` | ±1 dB | `rssi.c:58-64` | ±1 dB; ±2, ±3, ±4 dB | FM → "Sql hyst." |
| 4 | `dmr_tx_shift` | +3000 Hz | `radio_UV3x0.cpp:168`, `:730` | +3.0 kHz; −5.0 to +5.0 kHz, 100 Hz steps | DMR → "TX shift" |
| 4b | `pocsag_tx_shift` | +6000 Hz (Plus, UHF) | `radio_UV3x0.cpp:189`, `:722` | +6.0 kHz Plus, 0 others; −9.9 to +9.9 kHz, 100 Hz | POCSAG → "TX shift" |
| 5 | `tone_tail_dcs` | 134.4 Hz turn-off tone | `radio_UV3x0.cpp:852` | "Turn-off"; "No code" | FM → "DCS tail" |
| 6 | `smeter_scale` | S9 = −73 dBm | `utils.c:68`, `rssi.c:10` | −73 dBm; −93 dBm (IARU R.1 VHF/UHF) | Display → "S-meter S9" |
| 7 | `ysf_preamble` | 2 frames | `OpMode_YSF.cpp:20` | 2; 1 to 8 frames | Radio → "YSF Preamble" |
| 8 | `long_press_ms` | 700 ms | `input.h:21` | 700 ms; 500, 1000, 1500 ms | Accessibility → "Long press" |

### 1. FM microphone gain (MD-UV3x0, `CONFIG_FM_MIC_GAIN`)
`radio_setOpmode(OPMODE_FM)` sets the HR_C6000 input gain to −3 dB "as per
TYT firmware"; nobody has measured the deviation it gives on this radio.
TX audio level is the first thing a tester compares on air. The range
stops at +12 dB so the setting cannot drive the modulator far past the
level the other modes use (+6 dB, "found experimentally"). Applied in
`radio_setOpmode()` and again by `radio_updateConfiguration()` while in FM
(a setting change does not change the mode).

### 2. DMR microphone gain (MD-UV3x0)
`DMR_MIC_GAIN` 5 (0xE4 fine stage, 3 dB steps, −12 dB coarse stage) was
chosen by ear against the FM level ("6 dB hotter" comment). The AMBE
encoder is sensitive to input level; a tester compares reports from the
other end. Carried in `struct dmrConfig.micGain` (the 0-15 step), written
by the link layer when it sets up receive and when a configuration
arrives.

### 3. Squelch hysteresis
`rssi_sqlUpdate()` opens 1 dB above and closes 1 dB below the level. The
user's report was a squelch that flaps or stays open; the M3 radio check 2
measures exactly this. ±1 dB is little against the RSSI noise of the
AT1846S; comparing 1 to 4 dB on the radio settles it. Used by FM and the
SSTV speaker (shared helper). Carried in two spare bits of `rtxStatus`.

### 4. DMR and POCSAG TX frequency shift (MD-UV3x0, `CONFIG_TX_FREQ_SHIFT`)
DMR TX is shifted up 3 kHz because the MD-UV380 "transmits about 3 kHz
low" in the AT1846S DMR set-up, a figure taken from another firmware, not
measured here. POCSAG on the Plus UHF band is shifted 6 kHz (the 25 kHz
equivalent). Both depend on the radio's reference oscillator and are
exactly what a tester with a frequency counter wants to trim. Applied only
where today's code applies them (DMR modes; POCSAG on UHF, kept inside the
band); the defaults come from the target (`CONFIG_DMR_TX_SHIFT_HZ`,
`CONFIG_POCSAG_TX_SHIFT_HZ`), so the 5 W radio keeps 0 for POCSAG.

### 5. DCS tail signal (`CONFIG_TONE_TAIL`)
The DCS tail sends a 134.4 Hz tone, the turn-off code as the spec
describes it from a reference driver's behaviour: "**Verify** against a
commercial radio" (`tone-tail.md`). The variant "No code" drops the
sub-audio and keeps the carrier, as the CTCSS tail does, so the two can be
compared against the receiver at hand. Carried with the tail length in
`rtxStatus`.

### 6. S-meter reference
OpenRTX puts S9 at −73 dBm, the HF value; IARU Region 1 puts S9 at
−93 dBm above 30 MHz. M3 open question 1 asks which one; the setting shows
both. It moves the S-meter bars, the S-unit of the squelch on the main
screen and the fox hunt S-unit, never the squelch itself (dBm).

### 7. YSF preamble
Two frames of preamble before the header, "as MMDVM sends it with its
default TX delay". Repeaters and hotspots that wake slowly lose the header;
the TX delay is a standard knob on other YSF radios. Read by `OpMode_YSF`
at the start of each transmission.

### 8. Long press time
700 ms decides between a short and a long key press, and the multi-tap
text entry timeout. Not which key does what, only how long a press is; the
right value depends on the tester's hands and the keypad. Read by
`input_scanKeyboard()` and the UI through `input_longPressMs()`.

## Rejected

| Constant | Where | Why not |
|---|---|---|
| txDisable, TX power factors (`*_FACTOR_*`, `PLUS_*`), APC DAC, master power | `radio_UV3x0.cpp:151-192` | safety: TX power |
| DMR PA keying (`PA_MIN_ON_CYCLES`, `PA_MAX_ON_CYCLES`, `TX_OVER_MS`) | `dmr_UV3x0.cpp:87-96` | safety: PA gating |
| Band limits, the 300 MHz band split | `ui.c:867`, `rssi.c:9` | safety, and a hardware fact |
| POCSAG TX level, pre-compensation, inversion | `MD-UV3x0/hwconfig.h:113-116` | measured on the radio with an SDR; a target fact |
| HR_C6000 and AT1846S register values | drivers | chip values from documents, no reason to vary |
| DMR link timings (`START/END_TICK_TIMEOUT`, `WAKEUP_RETRY_MS` "as the TYT firmware", `RF_TX_LEAD_MS`, `CC_HOLD_MS`) | `dmr_UV3x0.cpp:66-77` | air-interface timing; a wrong value breaks DMR rather than giving a variant |
| DMR default talkgroup 9 | `threads.c:56` | fallback for a channel without contact: belongs to the channel |
| YSF destination "ALL" | `OpMode_YSF.cpp:31` | per channel (destination, DG-ID) |
| Scope settle time, sweep, fox hunt beep | `OpMode_Scope.hpp:111`, `ui_foxhunt.c:20` | owned by M6 |
| C6000 deviation, symbol path, FM copy level | M8/M9 drivers | owned by M9 |
| Scan and dual watch timings | M4, M5 branches | owned by those branches |
| Log flush, file system | M11 branch | owned by M11 |
| CTCSS phase reversal tail | `tone-tail.md` | AT1846S register unknown; the mode enum already reserves its values |
| RX tap level (stock I2S) | `stm32_i2s.cpp` | no gain stage in the driver, level not measured (M7 check 2); after that check |
| Settings save delay 2 s, check period | `state.c:25-26` | flash wear, nothing to compare on air |
| Squelch shown 2 s after a change, power-off hold 3 s | `ui.c:100`, `threads.c:48` | cosmetic / key handling |
| SSTV picture closes on the first key, not shown over a menu | M10 decision | UI behaviour of little use for radio tests; later |
| Save waits while the squelch is open | M2 decision | avoids an audio gap; nothing to compare |
| Unknown POCSAG baud sent at 1200 | `OpMode_POCSAG.cpp:84` | handling of a bad value |
| Update periods, block sizes, poll counts | OpModes | internal scheduling |
| SSTV LO 1700 Hz | M10 decision | decoder internal, centre of the band |

## Tests
- Unit: `rssi.cpp` gains the hysteresis widths and the S-meter shift.
- Emulator: every new menu entry shows its default and steps through its
  values; the value survives a restart (settings saved).
- Radio (none done, approval needed): see the progress file.

## Isolation
Commits per setting group: core (settings, rssi), drivers (MD-UV3x0),
rtx, ui. Target-only settings exist in `settings_t` on every target (the
layout does not depend on flags, as in M3); their menu entries and
`rtxStatus` fields are behind the target's flag.
