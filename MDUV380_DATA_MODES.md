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
`scripts/build_flash_mduv3x0.sh [--build-only] [--debug] <target>` builds a
target in the devcontainer and, without `--build-only`, flashes it. The
default target is `mduv3x0p`. Two shortcuts:

- `scripts/flash_mduv3x0_nonplus.sh [--build-only] [--debug] [--mod]`: the
  MD-UV380 / MD-UV390 without the Plus, `--mod` for the audio-mod build.
- `scripts/flash_mduv3x0_debug.sh [<target>]`: the debug build, see
  [Verification](#verification).

## Mode Status

On-radio results as of 2026-11-17. "Host tests" means the protocol code passes
its unit tests on Linux; it says nothing about RF behaviour.

| Mode | TX on the radio | RX on the radio | Needs the audio mod |
|---|---|---|---|
| FM | Works (existing path) | Works (existing path) | No |
| DMR voice | **Works** (0% BER on an MMDVM hotspot) | **Works**, but needs a strong signal and audio is sometimes rough | No |
| DMR2 voice (DMR with Codec2) | Untested | Untested | No |
| DMR SMS (Motorola TMS) | Untested | Untested | No |
| DMR SMS (DMR Standard, ETSI, Hytera, defined) | Untested | Untested | No |
| DMR position reports (LRRP) | Untested | Untested | No |
| DMR data from a PC (host link) | Untested | Untested | No |
| M17 | Existing software modem | Existing software decoder | Yes, for RX; mode hidden on stock builds |
| System Fusion voice (V/D mode 2, DN) | Untested; host tests pass | Untested; host tests pass | Yes, for TX and RX; mode hidden on stock builds |
| RTTY | **Works** | Untested | RX only |
| SMS over RTTY | Works (uses the RTTY transmitter) | Untested | RX only |
| POCSAG | **Works**: an SDR decodes every codeword with a valid BCH | Untested | RX only |
| APRS position / text | **Works** | Untested | RX only |
| CW | **Works**; carrier keying had carrier drift and lower output than FM, drift fix not yet tested (see below) | Audio keying only, untested | RX only |
| Hellschreiber (Feld-Hell) | Untested; host tests pass | Not implemented | — |
| DTMF | Untested; host tests pass | Not implemented | — |
| SSTV (14 modes, default Martin M1) | **Works**, test card and live screen | Not implemented | — |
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

Group voice calls through the HR_C6000 modem with an AMBE+2 codec run on the
MCU. With the TYT codec and the earlier link layer, TX worked (an MMDVM
hotspot decoded it with 0% BER, an SDR recording decoded to clean speech) and
RX worked but needed a strong signal; the current open codec and GPL link
layer have not been tried on the radio yet. The DMR ID, talkgroup filter and colour-code option
are in Settings → DMR; the talkgroup, timeslot and colour code come from the
channel. With no DMR ID set, TX is refused and the main screen shows "DMR: set
ID". Licensing and codec details are in [DMR Provenance](#dmr-provenance) and
[MDUV380_ARCHITECTURE.md](MDUV380_ARCHITECTURE.md).

**VFO timeslot and colour code.** Switching the VFO, or a channel in the
editor, to DMR sets colour code 1 and timeslot 1. In DMR mode the Macro Menu
keys 1–3 switch the timeslot and step the colour code. Simplex hotspots use
TS2.

**DMR2.** The same DMR link with Codec2 3200, the M17 codec, in place of
AMBE+2: each 72-bit voice frame holds a 64-bit Codec2 frame and a CRC-8.
The link control carries feature set ID 0x4F, so DMR mutes DMR2 calls and
hotspots leave the Codec2 frames alone. Only another DMR2 radio decodes the
voice. It is after DMR in the key 5 mode cycle and in the channel editor.
Details in [MDUV380_ARCHITECTURE.md](MDUV380_ARCHITECTURE.md), section 2.5.

**Receive setup.** The radio setup follows OpenGD77:

- The AT1846S has its own DMR mode (`AT1846S_OpMode::DMR_HRC6000`), with
  OpenGD77's register table (AF gain at maximum, filters, 12.5 kHz bandwidth
  bits).
- The HR_C6000 DMR registers are restored on every RX init. FM audio
  feedthrough is turned off (register 0x36), and the vocoder runs in
  SPI-under-MCU mode (0x06 bit 0).

The HR_C6000 interrupts wake the driver thread directly, so "next timeslot"
writes land within the slot, as in OpenGD77; on simplex, a late write made
the radio listen to the empty slots. The green LED lights as soon as the
radio syncs to a DMR signal.

**Transmit.** TX is shifted up by 3 kHz, as OpenGD77 does on this radio.
Between bursts the AT1846S returns to RX, and goes back to TX 25 ms into the
idle slot. If a burst starts before that, the RF transmit interrupt switches
it at once, as OpenGD77 does; the debug build counts these as "rf late". The
vocoder state is reset at the start of every call and every
transmission. TX waits for two bursts of encoded audio before the first voice
burst.

**Buffering.** RX playback starts once 6 AMBE frames (120 ms) are queued, and
the end of a call plays out after 80 ms without new frames.

### System Fusion

Yaesu System Fusion voice in V/D mode 2 (DN), on the `_mod` builds only:
the MCU needs the microphone and the discriminator, as for M17.

- `protocols/YSF/`: frames (FICH, header and terminator callsigns, data
  channel, voice channel) as MMDVMHost and MMDVM_CM build them, and a C4FM
  modem: 4FSK at 4800 symbols per second, root raised cosine with a
  roll-off of 0.2, ±2.7 kHz. The demodulator reuses the blocks of the M17
  one.
- Voice is AMBE+2, the DMR vocoder: each voice channel holds the 49 bits
  of a DMR AMBE+2 frame, converted both ways, through the DMR codec thread.
  The conversion is checked against the silence frames of MMDVM_CM.
- `OpMode_YSF`: a preamble, a header, a frame per 100 ms of speech and a
  terminator, from the own callsign to `ALL`, DG-ID 0. Received calls show
  their caller, destination and DG-ID.
- Not done: V/D mode 1 (DW), voice full rate (VW, IMBE), data, DG-ID
  selection, channels in the codeplug (the VFO only).

Untested on the radio. Check first against an MMDVM hotspot in YSF mode:
the deviation (±2.7 kHz) and the polarity, which follows M17's.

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
(21-bit capcode). Polarity is inverted (`CONFIG_POCSAG_TX_INVERTED`), which
gives the standard on air: the higher frequency is a 0. On the Plus, UHF POCSAG
TX is shifted up by 6 kHz (`POCSAG_TX_FREQUENCY_OFFSET` in `radio_UV3x0.cpp`)
to correct that radio's frequency error, as long as the shifted frequency stays
in band.

**Modulator response.** The two-point modulator's reference oscillator path
is low-passed by the PLL. SDR recordings showed that only about 25% of the
deviation followed the data at once; the rest arrived with a 5–9 ms time
constant. The first bit after each transition was under-deviated, so codewords
failed their BCH check. Two changes fix this:

- Both modulation points are driven: Q from the analog calibration, I from Q
  with the DMR calibration's I/Q ratio.
- The modulator pre-compensates the response:
  `x + gain · (x − lowpass(x))`, set by `CONFIG_POCSAG_TX_COMP_GAIN` (Q8,
  781 = 3.05) and `CONFIG_POCSAG_TX_COMP_TAU_US` (1550 µs).

Transitions overshoot to about 7× the steady level, so the amplitude is
4580 (`CONFIG_POCSAG_TX_AMPLITUDE`), for about ±4.4 kHz deviation.

Measured afterwards with a B210 at 431.125 MHz:

- every codeword of four pages passes BCH;
- the deviation is the same at every bit position, within about ±100 Hz;
- the deviation is about ±4.45 kHz;
- the carrier still wanders about 1–2 kHz over a batch, too slowly for the
  compensation to remove.

The compensation values come from this one radio; another unit may need its
own measurement. `_mod` builds decode POCSAG; Own RIC filters received pages
(0 accepts all).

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
characters. PTT sends the stored message (Settings → CW → Message) once;
Messages → New Message with transport CW sends a new one. Two keying modes
(Settings → CW → Keying Mode):

- **Carrier:** unmodulated carrier keyed on and off by the TIM5 pulse timer.
  The PA behaviour is set by the pulse-keying settings below.
- **Audio:** a 700 Hz tone keyed through the MCU audio TX path, so the carrier
  stays on for the whole message. `_mod` builds decode 700 Hz Morse at the
  configured WPM and show it on the main screen; this RX is untested.

TX works on the radio. **Known issues in carrier keying:** the carrier drifted
after each TX start, and the output is lower than in FM.

- **Drift:** the HR_C6000 kept frequency-modulating the carrier from the idle
  line input, through the same slow low-frequency path as in POCSAG. Carrier
  keying (OOK and CW Carrier) now sets both modulation gains to zero. This fix
  is not tested on the radio yet. Pulse PA Hold and Pulse PA Lead remain, for
  any drift caused by the PA pulling the VCO.
- **Lower power:** still unexplained. The APC DAC value is the same as in FM,
  so the candidates are the PA and APC loop not reaching full output within
  each pulse, or the AT1846S DMR-mode register set that pulse modes share
  with M17. Measure with a power meter rather than an SDR peak.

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

### FM Sub-Audio: CTCSS and DCS

FM channels carry a CTCSS tone or a DCS code (`CONFIG_DCS`, both builds):
the 104 standard codes, normal or inverted, sent and detected by the
AT1846S CDCSS block. `core/dcs.h` holds the codes and their Golay(23,12)
words; the chip takes the word bit-reversed (RadioFoundry's AT1846S driver
notes the datasheet example goes out backwards). TYT codeplugs store DCS as
octal digits tagged `0x8000` (normal) or `0xC000` (inverted); both are read
and written. Not tested on a radio yet; no DCS turn-off code at the end of a
transmission.

### FLEX and ERMES

Not implemented. 4FSK is only a modulation family: FLEX has 1600/2, 3200/2,
3200/4 and 6400/4 modes, and ERMES uses 4-FSK at 6250 bit/s. The HR_C6000
DMR modem is not a generic 4FSK modem, so each would need its own framing,
synchronisation and error correction. Check local rules before transmitting
on any paging frequency.

## Messages and Inbox

On MD-UV3x0, long F1 opens the Messages menu from the VFO or Memory screen
(see [MDUV380_MENU_TREE.md](MDUV380_MENU_TREE.md)). Compose → Transport
opens a list: RTTY SMS (20 characters, numeric recipient ID), POCSAG (40
characters, recipient RIC), APRS text (67 characters, recipient callsign),
DMR (64 characters, recipient DMR ID; DMR is Motorola TMS, and DMR
Standard, DMR ETSI, DMR Hytera and DMR Defined send the other formats), or CW, Hell (Hellschreiber) or DTMF
(52 characters, no recipient; DTMF takes 0–9, `*`, `#`, A–D only). New
Message opens the list of transports on the one of the current channel or
VFO mode (RTTY when that mode carries no messages); Enter opens the message
for it. It then sends one transmission
and returns to the previous mode. DMR messages are sent on the current
channel, which must be in DMR or DMR2. The inbox keeps the newest 2304
messages in a 64-sector ring (256 kB) in external flash starting at
0xF00000, beyond the MD-UV3x0 CPS tables, and browses all of them, reading
only the rows on screen. RTTY replies go to the
sender ID, APRS replies to the sender callsign; POCSAG pages carry no sender,
so replies go to the last destination. DMR replies go to the sender ID;
received DMR messages are acked when the sender asks for it.

Messages → DMR: Send Position sends the GPS fix as an LRRP report to
BrandMeister's APRS gateway, on the current channel, which must be in DMR or
DMR2. Received position reports land in the inbox as text.

## PC Host Link

Control, data over DMR, a packet spy and emulation (screen, keys, digital
voice audio) over the USB serial port, with `scripts/rtxctl.py`: see
[MDUV380_HOSTLINK.md](MDUV380_HOSTLINK.md).

## Settings Persistence

Settings and the VFO are saved to the internal flash about 2 s after a
confirmed change stops changing: a typed frequency after Enter, a mode
change, or a setting once its edit ends. Knob tuning is saved once you stop.
Nothing is written while PTT is held or the radio is transmitting, because a
flash erase stalls the CPU and would break modulation timing. Identical data
is not rewritten. In Memory mode the VFO is saved, not the memory channel.
Settings are also saved at power-off.

Settings and VFO share one 128 kB flash sector (sector 11), about 230 saves
of 567 bytes each; the sector is erased when it is full. Before 2026-11-16 the
code assumed 1024 saves: after about 230 the saves ran past the end of flash,
and the radio kept booting from an old save. Each save is now read back. If
it fails, the sector is erased and the save is written again as the first
block, so a sector left dirty by the old code recovers on its own. The flash
driver clears latched error flags before every erase and write, and resets
the data cache afterwards.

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

Below 50 mW (2026-12-25): Min, 1, 5, 10 and 25 mW come first in the
cycle. They are estimates (fractions of the 50 mW power control, plus
Settings → Radio → Low pwr trim); Min sets the power control to zero. See
[docs/specs/tx-power-low.md](docs/specs/tx-power-low.md).

## PC Codeplug Editor

`scripts/rtxc_editor.py` is a standalone Tk editor for OpenRTX `.rtxc` files:
add, edit and remove channels, add DMR contacts, and edit zone membership. It
keeps opaque record bytes, validates offsets and indices, and saves through a
temporary file that is re-parsed before an atomic replace. Run it with
`python3 scripts/rtxc_editor.py`; it needs Python Tk. It does not read or
write the radio.

## DMR Provenance

Until 2026-11-17 the MD-UV3x0 DMR driver was derived from the 2026 OpenGD77
release, whose licence forbids commercial use; do not redistribute firmware
built before. That driver is no longer in the history. Since 2026-11-17 `dmr_UV3x0.cpp` is
GPL-3.0-or-later, based on the GPL-era OpenGD77 HR_C6000 driver; it has not
been tried on the radio yet. Details, and what still blocks publishing the
repository, are in [MDUV380_LICENSING.md](MDUV380_LICENSING.md).

**Vocoder.** Free software: the mbelib-neo decoder and the OP25 encoder, in
`lib/openambe` (origin and changes in its README), glued by
`platform/drivers/audio/ambe_open.cpp`. It has not been tried on the radio
yet. The debug build prints its time per frame once per second ("ambe open
decode", "ambe open encode"); a frame is 20 ms. Until 2026-11-17 the build
merged the TYT codec image from the official MD-9600 firmware into the binary
instead; that path, its script and its build options are removed.

The TYT path's frame deinterleave table, copied from OpenGD77, sent two air
bits to C1 bit 21 and none to bit 22, and the unpacked bits were not cleared:
bit 22 took whatever byte was left on the decoder thread's stack. After a
transmission that memory held the encoder thread's data, the likely cause of
RX turning robotic after TX until a reboot. The open codec's table maps every
bit once.

## Verification

Host tests for the data modes:

```sh
meson test -C build_linux "RTTY encoder Test" "POCSAG codec Test" \
    "OOK waveform Test" "SSTV Martin M1 Test"
```

The SSTV test checks that a full frame has the nominal Martin M1 length at
8, 44.1 and 48 kHz. The POCSAG test also checks the TX pre-compensation.

**Debug build.** Define `ENABLE_STDIO` to get diagnostics over the USB serial
port (`/dev/ttyACM0`):

- the DMR link layer's counters, once per second: interrupts, received
  bursts, drop reasons, TX ring fill;
- the encoder start count after each transmission;
- every settings save, and the boot-time load results.

`scripts/flash_mduv3x0_debug.sh [<target>]` builds it in `build_cm4_debug`
and flashes it; add `--build-only` to only build. The script writes a copy of
`cross_cm4.txt` with `-DENABLE_STDIO` added to `build_cm4_debug_cross.txt`,
which meson needs again whenever it reconfigures. On-radio results are in the [Mode Status](#mode-status)
table. Before any radiated test, use a dummy load or attenuator and check
deviation and occupied bandwidth with test equipment.
