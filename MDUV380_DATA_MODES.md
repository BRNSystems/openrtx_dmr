<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
SPDX-License-Identifier: GPL-3.0-or-later
-->

# MD-UV3x0 Data Modes and Tooling

Current implementation and hardware capability reference for MD-UV380,
MD-UV390, and Plus 10W variants. This document supersedes older status claims
in [MDUV380_SIGNAL_PATHS.md](MDUV380_SIGNAL_PATHS.md) and
[MDUV380_ARCHITECTURE.md](MDUV380_ARCHITECTURE.md).
The complete default on-radio navigation tree is documented in
[MDUV380_MENU_TREE.md](MDUV380_MENU_TREE.md).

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

## Signal Paths

**Stock TX audio:** the STM32 MCU generates samples through `SINK_RTX` and the
PWM output, then the HR_C6000 `LINE_IN` analog FM path modulates the transmitter.
That path supports speech-band AFSK and the current RTTY transmitter without
the MCU audio modification. Deviation and audio level still need bench
calibration for each target.

**Stock RX audio:** the MCU has no usable connection to the demodulated RF
signal. The HR_C6000 continues to handle its built-in DMR modem, but it does not
expose a generic FLEX, ERMES, RTTY, or software-FSK receive stream.

**Modded RX audio:** the modification routes discriminator audio to PC3
(`AIN_RTX`), sampled by ADC2 channel 13 as `SOURCE_RTX`. The modded microphone
input is on PA3. A decoder still has to be implemented and validated for each
protocol; the hardware modification alone does not decode anything.

**PA control:** `TX_PA_EN` (PC5), `RF_APC_SW` (PC4), and `PA_SEL_SW` control
transmit power and band selection. DMR gates the PA per burst. Other new modes
must use the regular radio TX lifecycle or a dedicated timing-safe driver API;
they must not toggle the PA from the UI.

## Mode Status

| Mode | TX status | RX status | Modification |
|---|---|---|---|
| FM | Existing analog path | Existing analog path | None |
| DMR voice | Local proof of concept; radio test outstanding | HR_C6000 modem, software AMBE path | None |
| M17 | Existing software modem | Existing software decoder | Required for software RX; not selectable on stock builds |
| RTTY | Direct text setting and 45.45-baud AFSK OpMode | ITA2 decoder and sampled RX path; host loopback passes, radio test outstanding | TX: none; software RX: required |
| POCSAG | Saved RIC/baud/message settings and one-shot NRZ TX OpMode; RF deviation uncalibrated | Software discriminator decoder and RIC filtering; host loopback passes, radio test outstanding | TX: none; software RX: required |
| OOK fixed-code | Four saved profiles and one-shot TIM5 PA-gated TX OpMode; RF test outstanding | No usable envelope receiver path identified | TX: none; RX needs additional hardware |
| SMS over RTTY | Printable CRC-protected one-way envelope over the RTTY OpMode | Mod-only envelope validation and destination filtering | TX: none; software RX: required |
| APRS / AX.25 | GPS position UI-frame TX through 1200-baud AFSK; radio test outstanding | AX.25 frame parser exists, but no AFSK audio demodulator/OpMode RX hookup | TX: none; software RX: required |
| CW | Not implemented | Not implemented | TX keying may use stock hardware; software RX requires a sample path |
| SSTV | Martin M1 test-card TX | Not implemented | Stock audio TX; RX decoder still needed |
| FLEX | Not implemented | Not implemented | TX waveform path is plausible; RX requires mod and a FLEX decoder |
| ERMES | Not implemented | Not implemented | TX waveform path is plausible; RX requires mod and an ERMES decoder |

The existing protocol libraries are not all complete radio modes. POCSAG TX
uses the analog line-in path, and
modded builds connect discriminator samples to the software decoder; RF
deviation and actual radio reception remain untested.

### RTTY

The RTTY settings screen stores up to 52 characters in the appended
`settings_t.rtty_text` field. The selected mode transmits that text once when
PTT is pressed, using ITA2, 45.45 baud, 2125 Hz mark, 2295 Hz space, one start
bit, five LSB-first data bits, and 1.5 stop bits. A short mark lead-in allows
the receiver discriminator to settle. The TX encoder and RX decoder are in
`openrtx/src/protocols/data/rtty.c`; `OpMode_RTTY` connects them to the radio
audio paths.

The stock build deliberately exposes RTTY as **TX only**. Only `_mod` builds
start the `SOURCE_RTX` decoder stream. No MD-UV390 radio test has yet verified
deviation, receive sensitivity, or decoded text over RF.

### OOK and KeeLoq

The OOK library supports waveform construction for PT2262, EV1527, rc-switch,
Intertechno, and Manchester formats. Four profiles can be edited and saved on
the radio; each stores its name, protocol, code, secondary fields, pulse unit,
and repeat count. Blank profiles are inactive until saved. The OOK OpMode sends
the selected profile once on PTT using TIM5 interrupts to gate `TX_PA_EN` and
`RF_APC_SW`. This path compiles but has not been tested on hardware; verify
timing and RF output into a dummy load.

The radio has an FM discriminator, not an AM envelope detector. The M17 audio
modification does not add an OOK envelope path, and the AT1846S RSSI value is
not a substitute for sub-millisecond pulse capture. Consequently OOK RX is not
supported on either stock or `_mod` hardware as currently wired; it needs an
external envelope receiver or a board-level modification and timer input.

KeeLoq is a rolling-code access-control system, not a fixed OOK waveform. This
project does not implement rolling-code capture, key recovery, cloning, or
emulation. Fixed-code profiles remain a separate feature.

## FLEX and ERMES

4FSK is only a modulation family, not a shared protocol. FLEX has 1600/2 and
3200/2 two-level modes, plus 3200/4 and 6400/4 four-level modes. ERMES uses
4-FSK at 6250 bit/s (3125 symbols/s). The HR_C6000 DMR modem is not a generic
4FSK modem, so both protocols require separate framing, synchronization,
symbol timing, and error-correction implementations.

Stock MCU-to-radio audio makes TX waveform experiments plausible, but neither
protocol has a working transmitter yet. Software RX requires the modded
discriminator path and protocol-specific decoders. ERMES's historical band
does not imply that operation is authorized on a particular frequency or in a
particular region; verify local rules before transmitting.

### APRS / AX.25

With `CONFIG_APRS` and GPS enabled, PTT sends an uncompressed position report
from the current GPS fix using the configured callsign, APRS destination
`APRS`, symbol `/>`, AX.25 UI framing/FCS/bit stuffing, and 1200/2200 Hz AFSK at
1200 baud. The frame encoder, position formatter, and AFSK waveform generator
have host tests. An AX.25 UI-frame parser also validates FCS and extracts
addresses/payload, but it is not connected to an AFSK audio demodulator. Stock
TX is supported through the normal MCU audio path; RX still needs the AFSK
demodulator and a UI for received frames. The transmitter has not been
calibrated or tested on a radio.

### SSTV

SSTV mode sends a generated 160x128 color-bar test card in Martin M1 format,
scaled to the 320x256 over-air image, using the stock MCU audio TX path at
48 kHz. The streaming encoder and VIS/line timing have host tests. Image import
and RX decoding are not implemented yet; the receiver needs a robust sync and
tone estimator and has not been tested over RF.

### CW

CW settings select either **Carrier** keying (the original TIM5 PA-gated,
unmodulated carrier) or **Audio** keying (a 700 Hz tone keyed through the MCU
audio TX path). Both send the configured message once on PTT and support
letters, digits, spaces, and `. , ? / -` at 5-60 WPM. Audio mode decodes
700 Hz Morse on `_mod` discriminator samples using the configured WPM and
displays received text; carrier mode remains TX-only because its RF envelope
is not available as a usable audio signal on this FM discriminator path. CW
RF deviation and both receive/keying modes still need on-radio testing.

## SMS and PC Configuration

RTTY Settings can enable SMS mode and configure 24-bit source and destination
IDs. The SMS envelope carries a sequence byte, up to 20 printable characters,
and CRC-16/CCITT in a fixed 42-character ITA2-compatible text frame. TX sends
one envelope; modded RX checks CRC and accepts the configured destination or
broadcast. The received text is displayed by the RTTY screen. ACK/retry,
duplicate suppression, conversation storage, and interoperability with BRN's
binary `DataPacket` are not implemented. Direct RTTY text remains available.
DMR is not currently a messenger transport: the local DMR link interface only
queues AMBE voice frames and has no packet-data framing, addressing, or
reassembly API. A DMR option will need a real data-burst implementation rather
than wrapping message text in the voice codec.

On MD-UV3x0, F2 opens a shared Messages menu from VFO or Memory screens.
Compose selects RTTY SMS, POCSAG, or APRS text, enters a remembered recipient
and keypad message, then sends one transmission through the selected OpMode.
RTTY SMS allows 20 characters, POCSAG 40, and APRS 67. APRS GPS position
reports remain separate from text messages. The inbox retains the newest 144
messages in a four-sector external-flash ring and displays the latest eight.
RTTY replies use the received sender ID; APRS replies use the sender callsign;
POCSAG has no sender ID and replies to the last entered destination. POCSAG's
Own RIC receive filter is separate from its outgoing recipient. History starts
at 0xF00000, beyond the current MD-UV3x0 CPS tables.

The standalone Tk editor is `scripts/rtxc_editor.py`. It opens and validates
OpenRTX `.rtxc` files, supports adding/editing/removing channels, adding DMR
contacts, and creating/editing zone membership. It preserves opaque record
bytes, validates all offsets and indices, and saves through a temporary file
that is re-parsed before atomic replacement. Run it with `python3
scripts/rtxc_editor.py`; it requires Python Tk support. It edits local files;
radio read/write is not integrated into this editor yet.

## DMR Provenance

The MD-UV3x0 DMR driver is an isolated local proof of concept derived from the
`gdcko` OpenGD77 snapshot. Its source license has a non-commercial restriction.
This branch is being kept for private, non-commercial work at the user's
direction; do not redistribute the DMR-derived files or firmware. The hardware
interface remains in `openrtx/include/interfaces/dmr.h` so a clean replacement
can be made without changing the higher-level OpMode and codec interfaces.

## TX Power

The MD-UV3x0 master TX power cycle follows the local GDCKO levels: 50, 250,
500, 750 mW, 1, 2, 3 W, then 4/5 W; the Plus uses 5/10 W for the final two
steps. The master level caps the per-channel setting. A `+W-` custom entry uses
a 0-4095 APC DAC value configured in Radio Settings. Sub-1 W APC points are
derived from this radio's factory low-power calibration with GDCKO's
VHF/UHF-specific fractions; they are nominal only until calibrated with a
dummy load and power meter. The custom APC value is clamped by the channel's
power ceiling.

## Verification

Portable protocol tests:

```sh
meson test -C build_linux "RTTY encoder Test" "POCSAG codec Test" "OOK waveform Test"
```

The MD-UV3x0 stock and modded targets have compiled in the OpenRTX devcontainer.
No RTTY RF test or receive test on a physical radio has been performed. Before
any radiated test, use a dummy load or suitable attenuator and verify occupied
bandwidth and deviation with test equipment.