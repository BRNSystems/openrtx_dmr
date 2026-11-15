<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
SPDX-License-Identifier: GPL-3.0-or-later
-->

# MD-UV3x0 Data Modes and Tooling

Current implementation, test status and parameter reference for the MD-UV380,
MD-UV390 and Plus 10 W variants. This document supersedes older status claims
in [MDUV380_SIGNAL_PATHS.md](MDUV380_SIGNAL_PATHS.md) and
[MDUV380_ARCHITECTURE.md](MDUV380_ARCHITECTURE.md). Every on-radio screen and
setting is listed in [MDUV380_MENU_TREE.md](MDUV380_MENU_TREE.md).

## Build Variants

| Meson target | Hardware | MCU audio modification | Software RX |
|---|---|---:|---|
| `openrtx_mduv3x0` | MD-UV380/390, 5 W | No | No discriminator samples to MCU |
| `openrtx_mduv3x0_mod` | MD-UV380/390, 5 W | Yes | Yes, through `AIN_RTX` / ADC2 |
| `openrtx_mduv3x0p` | Plus 10 W | No | No discriminator samples to MCU |
| `openrtx_mduv3x0p_mod` | Plus 10 W | Yes | Yes, through `AIN_RTX` / ADC2 |

The `_mod` targets define `CONFIG_MCU_AUDIO_MOD`; the target configuration then
defines `CONFIG_M17` and `CONFIG_DATA_RX`. The Plus variants change PA power
calibration and pin assignments, not the audio paths.
`scripts/build_flash_mduv3x0.sh [--build-only] <target>` builds a target in
the devcontainer and, without `--build-only`, flashes it.

## Mode Status

On-radio results as of 2026-11-15. "Host tests" means the protocol code passes
its unit tests on Linux; it says nothing about RF behaviour.

| Mode | TX on the radio | RX on the radio | Needs the audio mod |
|---|---|---|---|
| FM | Works (existing path) | Works (existing path) | No |
| DMR voice | **Works** | Untested | No |
| M17 | Existing software modem | Existing software decoder | Yes, for RX; mode hidden on stock builds |
| RTTY | **Works** | Untested | RX only |
| SMS over RTTY | Works (uses the RTTY transmitter) | Untested | RX only |
| POCSAG | **Partly works**: receivers decode it only intermittently, with lenient decoding | Untested | RX only |
| APRS position / text | **Works** | Untested | RX only |
| CW | **Works**, with carrier drift and lower output than FM in carrier keying (see below) | Audio keying only, untested | RX only |
| SSTV (Martin M1) | **Works**, test card and live screen | Not implemented | — |
| OOK fixed-code | Not yet tested over RF | Not possible with current hardware | — |
| FLEX, ERMES | Not implemented | Not implemented | RX would need it |

## Signal Paths

**Stock TX audio:** the STM32 generates samples through `SINK_RTX` and the
PWM output (TIM3 channel 3 on PC8, sample clock TIM7 at exactly 48 kHz), then
the HR_C6000 `LINE_IN` analog FM path modulates the transmitter. RTTY, POCSAG,
APRS, CW audio keying and SSTV use this path, with the AT1846S in DMR mode at
25 kHz bandwidth and the HR_C6000 input gain at +6 dB.

**Stock RX audio:** the MCU has no connection to the demodulated RF signal.
The HR_C6000 still runs its built-in DMR modem, but does not expose a generic
receive stream for other modes.

**Modded RX audio:** the modification routes discriminator audio to PC3
(`AIN_RTX`), sampled by ADC2 channel 13 as `SOURCE_RTX`. The modded microphone
input is on PA3. Each data mode has its own software decoder on this stream.

**PA control:** `TX_PA_EN` (PC5), `RF_APC_SW` (PC4) and `PA_SEL_SW` control
the PA and band selection; DAC1 (`APC_REF`, PA4) sets the output power. DMR
gates the PA per burst. OOK and CW carrier keying switch the PA from a TIM5
interrupt (see [Pulse Keying](#pulse-keying-ook-and-cw-carrier)). Nothing
toggles the PA from the UI.

## Modes

### DMR

Group voice calls through the HR_C6000 modem with the TYT AMBE+2 codec run on
the MCU. TX has been confirmed on the radio; RX has not been tried yet. The
DMR ID, talkgroup filter and colour-code option are in Settings → DMR; the
talkgroup, timeslot and colour code come from the channel. With no DMR ID set,
TX is refused and the main screen shows "DMR: set ID". Licensing and codec
details are in [DMR Provenance](#dmr-provenance) and
[MDUV380_ARCHITECTURE.md](MDUV380_ARCHITECTURE.md).

### RTTY

ITA2, 45.45 baud, 2125 Hz mark, 2295 Hz space, one start bit, five LSB-first
data bits, 1.5 stop bits, with a short mark lead-in so the receiver settles.
PTT sends Settings → RTTY → Message (up to 52 characters) once. TX works on
the radio. `_mod` builds also decode RTTY and show the text on the main
screen; that receive path has not been tested over RF. Encoder and decoder:
`openrtx/src/protocols/data/rtty.c`; OpMode: `OpMode_RTTY.cpp`.

**SMS over RTTY.** With SMS Mode on, the message is wrapped in a printable,
CRC-16/CCITT-protected envelope: 24-bit source ID, 24-bit destination ID, a
sequence byte and up to 20 characters, in a fixed 42-character
ITA2-compatible frame. `_mod` RX checks the CRC and accepts the configured
destination or broadcast. There is no ACK, retry or duplicate suppression,
and it is not compatible with BRN's binary `DataPacket`.

### POCSAG

NRZ FSK through the line-in path at 512, 1200 or 2400 baud: a 576-bit
preamble, then batches of a sync word and 16 codewords. It sends an
alphanumeric page of up to 40 printable characters to the destination RIC
(21-bit capcode). The MD-UV3x0 build uses an amplitude of 20400 and inverted
polarity (`CONFIG_POCSAG_TX_AMPLITUDE`, `CONFIG_POCSAG_TX_INVERTED` in
`hwconfig.h`). On the Plus, UHF POCSAG TX is shifted up by 6 kHz
(`POCSAG_TX_FREQUENCY_OFFSET` in `radio_UV3x0.cpp`) to correct that radio's
frequency error, as long as the shifted frequency stays in band.

Status: receivers decode pages only intermittently, and only with lenient
decoding. Likely causes are deviation level, the frequency error and the low
end of the line-in path; deviation and frequency have not been measured.
`_mod` builds decode POCSAG; Own RIC filters received pages (0 accepts all).

### APRS / AX.25

PTT in APRS mode sends an uncompressed position report from the current GPS
fix: source is the configured callsign, destination `APRS`, symbol `/>`,
AX.25 UI framing with FCS and bit stuffing, 1200/2200 Hz AFSK at 1200 baud.
Messages → New Message with transport APRS sends an APRS text message (up to
67 characters) to the addressee callsign. TX works on the radio. `_mod`
builds run an AFSK demodulator (`ax25_demodulator.c`) and put received APRS
text messages addressed to this station into the inbox; that has not been
tested over RF.

### CW

Morse code at 5–60 WPM; letters, digits, space and `. , ? / -`; up to 52
characters. PTT, or Messages → CW → Send Now, sends the message once. Two
keying modes (Settings → CW → Keying Mode):

- **Carrier:** unmodulated carrier keyed on and off by the TIM5 pulse timer.
  The PA behaviour is set by the pulse-keying settings below.
- **Audio:** a 700 Hz tone keyed through the MCU audio TX path, so the carrier
  stays on for the whole message. `_mod` builds decode 700 Hz Morse at the
  configured WPM and show it on the main screen; this RX is untested.

TX works on the radio. **Known issues in carrier keying:** the carrier drifts,
and the output is lower than in FM. Both are unexplained so far. The drift
is probably the VCO being pulled each time the PA switches; Pulse PA Hold and
Pulse PA Lead are there to test that. For the lower power, the APC DAC value
is the same as in FM, so the candidates are the PA and APC loop not reaching
full output within each pulse, or the AT1846S DMR-mode register set that
pulse modes share with M17. Measure with a power meter rather than an SDR
peak.

### SSTV

Martin M1 (VIS 44): 320×256, green-blue-red line order. Each line is a
4.862 ms sync and four 0.572 ms separators around three 146.432 ms colour
scans, 446.446 ms in total; the whole frame is about 115 s. Segment boundaries
come from an absolute timeline, so the line length has no rounding drift. The
source is chosen in Messages → SSTV:

- **Test Card:** eight vertical colour bars.
- **Screen:** the live LCD framebuffer, streamed pixel by pixel while sending.
  The 160×128 screen maps to 320×256 as exact 2×2 pixels, at the LCD's RGB565
  colour depth. Anything that changes on screen during the 115 s shows up in
  the lines sent after the change.

TX works on the radio. There is no receive decoder.

### OOK Fixed-Code Remotes

Four saved profiles (Settings → OOK Remotes). PTT in OOK mode sends the
profile saved most recently, shown on the main screen as "OOK <name>". The
encoder is `openrtx/src/protocols/data/ook.c`. Each profile stores:

| Field | Range | Meaning |
|---|---|---|
| Name | up to 15 characters | Shown in the list and on the main screen |
| Protocol | see below | Waveform format |
| Code / Argument / Extra | per protocol | See the next table; the editor labels them per protocol |
| Pulse us | 50–5000 µs | Base timing unit T |
| Repeats | 1–10 | Complete frames sent back to back |

| Protocol | Code | Argument | Extra | Frame |
|---|---|---|---|---|
| PT2262 | Trits: typed one key per trit, 0, 1 or 2 (= F), shown as `0F01…` | Trit count, 1–12, set from what you type | Unused | Per trit: 0 = two zero symbols, 1 = two one symbols, F = zero then one (zero = 1T high, 3T low; one = 3T high, 1T low); then sync 1T high, 31T low |
| EV1527 | 20-bit address (0–1048575) | 4-bit key, 0–15 | Unused | 24 bits (address then key), MSB first, rc-switch protocol 1 timing, then sync |
| rc-switch | Data word | Bit count, 1–32 | rc-switch protocol, 1–7 | Bits MSB first, then sync, using that protocol's ratios |
| Intertechno | 26-bit address | Unit, 0–15 | On/Off, 0–1 | Start 1T/10T, 32 bits (address, group = 0, on/off, unit) each as two 1T/1T and 1T/5T pairs, end 1T/40T |
| Manchester | Data word | Bit count, 1–32 | Unused | Each bit as two T halves (1 = high then low), then a 20T low gap |

The rc-switch protocol number selects its pulse ratios, but the timing unit
always comes from Pulse us, so set it to the protocol's nominal value:

| rc-switch | Nominal T | Sync (high, low) | Zero | One | Notes |
|---|---|---|---|---|---|
| 1 | 350 µs | 1, 31 | 1, 3 | 3, 1 | Most common; also used by PT2262 and EV1527 |
| 2 | 650 µs | 1, 10 | 1, 2 | 2, 1 | |
| 3 | 100 µs | 30, 71 | 4, 11 | 9, 6 | |
| 4 | 380 µs | 1, 6 | 1, 3 | 3, 1 | |
| 5 | 500 µs | 6, 14 | 1, 2 | 2, 1 | |
| 6 | 450 µs | 23, 1 | 1, 2 | 2, 1 | Inverted (HT6P20B) |
| 7 | 150 µs | 2, 62 | 1, 6 | 6, 1 | HS2303-PT |

The editor accepts digits only. A value out of range for its field is
rejected with the error prompt, and Save Profile is refused until the whole
profile is valid for its protocol. Other numeric fields are entered in
decimal; there is no hex entry.

OOK has not been tested over RF yet; check timing and output into a dummy
load. There is no OOK receiver: the radio has an FM discriminator, not an AM
envelope detector, and the audio mod does not add one. KeeLoq and other
rolling-code systems are not supported.

### Pulse Keying (OOK and CW Carrier)

A TIM5 interrupt walks the pulse list at 1 µs resolution. Two runtime
settings in Settings → Radio control the PA:

| Setting | Default | Effect |
|---|---|---|
| Pulse PA Hold | Off | **Off:** `TX_PA_EN` and `RF_APC_SW` switch together on every pulse. **On:** `TX_PA_EN` turns on at TX start and stays on until TX ends; only `RF_APC_SW` is switched. Holding the PA keeps its load on the VCO constant, to reduce drift. |
| Pulse PA Lead | 0 ms | Delay from TX start to the first pulse, 0–5000 ms in 100 ms steps. With PA Hold on, this is how long the PA settles before the first pulse. |

With PA Hold on, the PA is powered but has no APC drive between pulses;
check on an SDR whether any carrier leaks out in the gaps.

### FLEX and ERMES

Not implemented. 4FSK is only a modulation family: FLEX has 1600/2, 3200/2,
3200/4 and 6400/4 modes, and ERMES uses 4-FSK at 6250 bit/s. The HR_C6000
DMR modem is not a generic 4FSK modem, so each would need its own framing,
synchronisation and error correction. Check local rules before transmitting
on any paging frequency.

## Messages and Inbox

On MD-UV3x0, long F1 opens the Messages menu from the VFO or Memory screen
(see [MDUV380_MENU_TREE.md](MDUV380_MENU_TREE.md)). Compose picks RTTY SMS
(20 characters, numeric recipient ID), POCSAG (40 characters, recipient RIC)
or APRS text (67 characters, recipient callsign), then sends one
transmission and returns to the previous mode. The inbox keeps the newest 144
messages in a four-sector ring in external flash starting at 0xF00000, beyond
the MD-UV3x0 CPS tables, and shows the latest eight. RTTY replies go to the
sender ID, APRS replies to the sender callsign; POCSAG pages carry no sender,
so replies go to the last destination. DMR is not a messenger transport: the
DMR link only carries AMBE voice frames.

## Settings Persistence

Settings and the VFO are saved to the internal flash about 2 s after a
confirmed change stops changing: a typed frequency after Enter, a mode
change, or a setting once its edit ends. Knob tuning is saved once you stop.
Nothing is written while PTT is held or the radio is transmitting, because a
flash erase stalls the CPU and would break modulation timing. Identical data
is not rewritten. In Memory mode the VFO is saved, not the memory channel.
Settings are also saved at power-off.

Appending a field to `settings_t` changes the stored layout. The first boot
after flashing such a build starts from default settings and VFO.

## TX Power

The master TX power cycle follows the local GDCKO levels: 50, 250, 500,
750 mW, 1, 2, 3 W, then 4/5 W; the Plus uses 5/10 W for the final two steps.
The master level caps the per-channel setting. Custom APC (Settings → Radio)
is a 0–4095 APC DAC value, also capped by the channel power. Sub-1 W APC
points come from this radio's factory low-power calibration with GDCKO's
VHF/UHF fractions; they are nominal until checked with a dummy load and power
meter.

## PC Codeplug Editor

`scripts/rtxc_editor.py` is a standalone Tk editor for OpenRTX `.rtxc` files:
add, edit and remove channels, add DMR contacts, and edit zone membership. It
keeps opaque record bytes, validates offsets and indices, and saves through a
temporary file that is re-parsed before an atomic replace. Run it with
`python3 scripts/rtxc_editor.py`; it needs Python Tk. It does not read or
write the radio.

## DMR Provenance

The MD-UV3x0 DMR driver is a local proof of concept derived from the `gdcko`
OpenGD77 snapshot, whose license forbids commercial use. This branch is kept
for private, non-commercial work; do not redistribute the DMR-derived files
or firmware. The hardware interface stays in
`openrtx/include/interfaces/dmr.h`, so a clean replacement can be made
without changing the OpMode or codec interfaces.

## Verification

Host tests for the data modes:

```sh
meson test -C build_linux "RTTY encoder Test" "POCSAG codec Test" \
    "OOK waveform Test" "SSTV Martin M1 Test"
```

The SSTV test checks that a full frame has the nominal Martin M1 length at
8, 44.1 and 48 kHz. On-radio results are in the [Mode Status](#mode-status)
table. Before any radiated test, use a dummy load or attenuator and check
deviation and occupied bandwidth with test equipment.
