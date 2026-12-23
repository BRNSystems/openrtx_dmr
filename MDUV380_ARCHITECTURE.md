<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
SPDX-License-Identifier: GPL-3.0-or-later
-->

# MD-UV380 Plus 10W, DMR, POCSAG, SMS and OOK: architecture

For the current stock/modded target matrix, RTTY implementation, OOK/POCSAG
status, RX hardware limits, SMS plan, and PC-tool status, see
[MDUV380_DATA_MODES.md](MDUV380_DATA_MODES.md). This file preserves the
original design notes and historical implementation details.

Technical design of the work on the `mduv3x0p` branch. Signal paths and
hardware background are in `MDUV380_SIGNAL_PATHS.md`. Work in progress and
what comes next are in [MDUV380_WORK_PLAN.md](MDUV380_WORK_PLAN.md) and
[MDUV380_PROGRESS.md](MDUV380_PROGRESS.md).

Historical status legend: **done** meant built but not radio-tested at the
time these notes were written; see the current-status document above.

> This is a private proof of concept. The DMR part mixes GPL-3.0 OpenRTX
> code with OpenGD77 code under a no-commercial-use licence and with TYT's
> proprietary AMBE+2 codec. The result cannot be distributed: do not push it,
> open a PR with it, or let CI publish its binaries. The codec is isolated
> behind one interface so a free implementation can replace it later.

## 1. MD-UV380 Plus 10W target (done)

The Plus 10W is the MD-UV380 board with two pins swapped and a 10 W PA. It
is a variant of the existing target, not a new one.

| Layer | File | Change |
|---|---|---|
| Build | `meson.build` | New target `mduv3x0p`: the `mduv3x0` sources and options plus `PLATFORM_MDUV3x0P`. `PLATFORM_MDUV3x0` stays defined, so all shared MD-UV380 code applies unchanged. Wrapped with the same `UV3X0` bootloader key. |
| Board | `platform/targets/MD-UV3x0/pinmap.h` | `LCD_BKLIGHT` = PC6 and `PA_SEL_SW` = PD8 on the Plus (PD8 / PC6 on the 5 W). Source: `Core/Inc/main.h` in OpenGD77. |
| Board | `platform/targets/MD-UV3x0/hwconfig.h` | `CONFIG_TX_POWER_LOW/MID/HIGH` = 1000 / 5000 / 10000 mW on the Plus. |
| Core | `openrtx/include/core/cps.h` | Defaults for those three macros (1000 / 2500 / 5000), so every other target is unchanged. |
| UI | `openrtx/src/ui/default/ui.c` | The power key cycles through the three `CONFIG_TX_POWER_*` levels instead of hard-coded values. |
| CPS | `platform/drivers/CPS/cps_io_native_MDUV3x0.c` | TYT codeplug low/mid/high map to the same three levels. |
| NVM | `platform/drivers/NVM/nvmem_MDx.c`, `calibInfo_MDx.h` | Also reads the factory mid-power table (security register 2, 0x2090 UHF ×9, 0x2099 VHF ×5) into a new `txMidPower` field. |
| Radio | `platform/drivers/baseband/radio_UV3x0.cpp` | `apcFromPower()` maps mW to the APC DAC value. On the 5 W radio: unchanged, linear between factory low (1 W) and high (5 W). On the Plus: the factory low, mid and high values are scaled by OpenGD77's factors (VHF 0.65 / 1.25 / 1.40, UHF 0.70 / 1.20 / 1.35, clamped to 255) into 1 W, 5 W and 10 W points, and power is interpolated linearly in two segments. |
| CI | `.github/workflows/*.yml`, `AGENTS.md` | Builds, collects and labels `openrtx_mduv3x0p`. |

Not ported from OpenGD77, deliberately: the volume-knob ADC limits (within a
few mV of the existing curve) and the identification strings.

Verification so far: the Linux build and its 15 unit tests pass. The ARM
build of `mduv3x0p`, `mduv3x0`, `md3x0`, `md9600` and `dm1701` compiles in the
OpenRTX devcontainer. Nothing has been tested on a radio yet: power levels
need checking with a dummy load and power meter.

## 2. DMR (done, not yet tested on a radio)

### 2.1 Layering

```
openrtx/src/rtx/OpMode_DMR.cpp        mode FSM: RX/TX, PTT, squelch, LEDs
        │  uses
        ├── openrtx/include/core/dmr_codec.h    DMR frame queue + codec thread
        │       ├── platform/.../ambe_open.cpp  DMR: lib/openambe (free AMBE+2)
        │       └── openrtx/src/core/codec2_dmr.c  DMR2: Codec2 3200, as M17
        └── openrtx/include/interfaces/dmr.h    hardware-agnostic DMR link API
                └── platform/drivers/baseband/dmr_UV3x0.cpp
                        HR_C6000 DMR state machine, interrupts, PA keying
```

* `dmr.h` is the only thing `OpMode_DMR` knows about the hardware: configure
  (own ID, destination talkgroup, colour code, timeslot), start/stop RX and
  TX, exchange 27-byte voice frames (3 × 9-byte AMBE), and read the last
  received source and destination IDs.
* The codec sits behind `dmr_codec.h`, built like `core/audio_codec.c` (the
  M17 one): a high-priority thread with a 16 kB stack, a bounded frame
  queue buffered for the 3-frame bursts, `startEncode(path)` /
  `startDecode(path)` on an audio path. The vocoder itself is a
  `struct vocoder_ops` (`core/vocoder.h`) given to `dmrCodec_init()`:
  `ambe_ops` for DMR, `codec2Dmr_ops` for DMR2.
* Nothing DMR-specific goes into the generic `rtxStatus_t` beyond what
  `rtx_configure` already carries; DMR channel data (`dmrInfo_t`: colour
  code, timeslot, contact) already exists in `cps.h`.

### 2.2 HR_C6000 driver (`dmr_UV3x0.cpp`)

Follows the GPL-era OpenGD77 `HR-C6000.c` (GPL-2.0-or-later, open-ham/OpenGD77
commit `b843c1f`; see [MDUV380_LICENSING.md](MDUV380_LICENSING.md)), reduced to
voice calls:

* **Init / mode switch:** on top of the OpenRTX HR_C6000 init, the DMR
  registers of that driver and of OpenRTX's `dmrMode()` (reg 0x10 = 0x6E for
  DMR Tier II timeslot mode, sync detection, MS sync pattern, interrupt mask
  0x81 = 0x19).
* **Interrupts:** EXTI0 (PC0, timeslot), EXTI1 (PC1, system), EXTI2 (PC2, RF
  TX), falling edge. The HR_C6000 SPI is shared with the FM code and the
  sound FIFO under a pthread mutex, so the handlers do **not** touch SPI:
  they record which line fired and wake a dedicated high-priority DMR thread
  with Miosix `Thread::IRQwakeup()`, the same pattern as the display driver.
  The thread runs the state machine. The TDMA slot is 30 ms; thread wake-up
  latency is well under 1 ms.
* **Exception:** PA keying is timing critical (on at the RF TX interrupt, off
  ≥ 20 ms later at the next timeslot interrupt). The PA GPIOs are not on the
  shared SPI, so the ISR toggles them directly. The AT1846S TX/RX switch
  (reg 0x30) is on I2C and is done from the thread.
* **RX state machine:** IDLE → RX_1 ⇄ RX_2 → RX_END, with timeslot
  agree/disagree tracking (trusted after 5 agreeing slots, resync after 4
  disagreements), colour-code and CRC checks, terminator detection, and
  timeouts (20 slots idle, 13 slots in RX).
* **TX state machine:** TX_START_1…5 (voice LC header, sent three times),
  then TX_1 / TX_2 alternating with voice frames A–F, then TX_END_1/2
  (terminator with LC). In repeater mode, TX waits for the repeater's
  timeslot and uses the opposite slot timing; repeater wake-up
  (REPEATER_WAKE_1…3) is included.
* **Left out:** hotspot mode, talker alias, colour-code scanning, monitor
  mode, DMR data/SMS.

### 2.3 Codec plumbing

* **Vocoder:** `lib/openambe`, the mbelib-neo decoder and the OP25 encoder
  (from OpenDMR), built as a static library at `-O2` with single precision
  constants; origin and local changes in `lib/openambe/README.md`. Until
  2026-11-17 the build merged the TYT codec image from the MD-9600 firmware
  into the binary instead; that path is removed.
* **Frames:** each AMBE+2 frame is 20 ms = 160 samples at 8 kHz in 72 bits,
  exchanged with the HR_C6000 in DMR air order. `ambe_open.cpp` deinterleaves
  received frames into the decoder's bit planes (a table checked against the
  DSD and OP25 tables), and the encoder interleaves its output itself.
* **Memory:** about 25 kB of heap while DMR runs (encoder, decoder state, a
  7 kB DCT cache, the FFT plan), allocated by `ambe_ops.init` and freed by
  `ambe_ops.terminate`; no static buffers.
* **Audio:** RX PCM goes out through the existing `SINK_SPK` path (HR_C6000
  sound FIFO, `Cx000_dac`), and TX PCM comes from `SOURCE_MIC` (MCU ADC), the
  same paths M17 uses. No I2S, unlike OpenGD77.

### 2.4 UI and codeplug

* Mode cycle (macro menu, key 5) includes RTTY, M17 on modded targets, and DMR.
* Settings include the DMR ID, received talkgroup filter, and any-colour-code
  option. With no ID, DMR TX is refused and the main screen shows "DMR: set ID".
* The main screen shows `DMR TG<n> TS<n> CC<n>` when idle and the caller's ID
  and talkgroup while a call is received.
* `cps_io_native_MDUV3x0.c` already maps TYT DMR channels (colour code,
  timeslot, contact). The talkgroup is the channel's contact; with no valid
  contact it falls back to TG 9.
* Remaining gaps include hotspot mode, talker alias, DMR data, colour-code
  scanning, and radio validation. The DMR-derived driver remains local-only
  because of its upstream non-commercial license restriction.

### 2.5 DMR2

DMR2 (`OPMODE_DMR2`) is a separate operating mode: DMR with Codec2 instead
of AMBE+2. DMR itself is unchanged and stays standard AMBE+2 DMR.
`OpMode_DMR2` derives from `OpMode_DMR` and only passes it the Codec2
vocoder, so the link layer, codec thread, RF setup and channel settings are
shared.

* **Frames:** a DMR voice frame is 72 bits per 20 ms; Codec2 3200, the M17
  mode, is 64 bits per 20 ms. Each frame carries the 8 Codec2 bytes and
  their CRC-8/I-432-1 (`crc_itu8()` in `core/crc.h`). The CRC tells Codec2
  from AMBE+2, and catches bit errors, which DMR does not correct in voice
  frames. A frame that fails it is played as silence. There is no FEC on
  the Codec2 bits, so DMR2 has less margin than DMR.
* **Flag:** the link control of a DMR2 call carries feature set ID 0x4F
  (`CODEC2_DMR_FID`) instead of 0x00. The call stays a standard group or
  private voice call. DMR2 plays only calls with that FID, and DMR mutes
  them. MMDVMHost regenerates the AMBE+2 FEC of voice frames only for FID
  0x00 and 0x10, so hotspots pass Codec2 frames unchanged. 0x4F is not a
  known manufacturer FID (SDRTrunk's list), but it is not allocated by the
  DMR Association either.
* **Air interface:** unchanged otherwise. Repeaters and networks carry the
  bursts, IDs and talkgroups normally, and only a DMR2 radio decodes the
  voice. Untested on BrandMeister: its routing ignores the FID, but its AMBE
  features (Hoseline, cross-mode bridges) will turn DMR2 into noise. Use a
  private call or an unused talkgroup; a private call to the Parrot (9990)
  checks that the path is transparent.
* **Codeplug:** the TYT channel record keeps the mode in 2 bits, analog (1)
  and digital (2). DMR2 channels are stored as 3, a value the TYT firmware
  does not use; the stock CPS and firmware may not show such channels.
* **UI:** the key 5 mode cycle goes DMR → DMR2 → FM, and the channel editor
  cycles FM, DMR and DMR2. DMR ↔ DMR2 keeps the timeslot, colour code and
  contact. The main screen shows `DMR2 TG<n> TS<n> CC<n>`.

### 2.6 DMR SMS

Text messages over DMR, as BrandMeister and most DMR radios exchange them:
the Motorola Text Messaging Service, a UDP datagram to port 4007 (radio N is
IPv4 address 12.N, text in UTF-16LE), in an unconfirmed data packet of a data
header and rate 1/2 blocks with a CRC-32 (ETSI TS 102 361-1 9.2.6, B.3.9).

* `protocols/data/dmr_data.c` builds and reassembles unconfirmed data
  packets of any service access point, up to 500 bytes;
  `protocols/data/dmr_sms.c` puts TMS messages in them. Both are
  hardware-agnostic. The CRCs are checked against captured traffic, and
  parsing against a TMS PDU of another implementation
  (`tests/unit/dmr_sms.cpp`).
* The host link (`core/hostlink.c`, [MDUV380_HOSTLINK.md](MDUV380_HOSTLINK.md))
  hands `OpMode_DMR` packets and raw bursts from a PC, and gets every packet
  received.
* `dmr_UV3x0.cpp` sends data header (type 6) and rate 1/2 (type 7) bursts
  the way it sends the voice LC header: the 12-byte payload in the data
  registers, the data type in the upper nibble of register 0x50. That the
  HR_C6000 handles these two types this way is inferred from the types it
  is known to handle, not yet verified on the radio.
* `OpMode_DMR` sends the messenger's message, acks received messages that
  ask for it, drops repeats and its own messages coming back from a
  repeater. It works in DMR and DMR2. Messages are sent only from a channel
  already in DMR or DMR2, as FM channels have no timeslot or colour code.
* Private messages only, IPv4 headers uncompressed (SAP 4). Radios that
  send UDP/IP header compression (SAP 3) are not decoded yet.
* The other text formats: DMR Standard (AnyTone), ETSI IP text, Hytera and
  ETSI defined short data. `dmr_data.c` also builds and reads defined short
  data packets (`DD_HEAD`), which carry the last two. Each format is a
  messenger transport, so that a reply goes back in the format received.
* `protocols/data/dmr_udp.c` builds and reads the IPv4 and UDP headers,
  shared by TMS and LRRP.
* Position reports: `protocols/data/dmr_lrrp.c` builds the Motorola LRRP
  Triggered Location Report that BrandMeister forwards to APRS-IS (UDP port
  4001, to the APRS gateway MCC999 of a seven-digit DMR ID), and reads any
  location report. `OpMode_DMR` sends the GPS fix on request and publishes
  received reports to the inbox as text. Formatting uses no printf: it runs
  on the 512-byte rtx thread stack (`tests/unit/dmr_lrrp.cpp`).

### 2.7 Test plan (on the radio)

1. Without the donor file: FM and M17 still work, DMR shows "codec missing".
2. With the codec merged: receive a local repeater or hotspot on a known
   talkgroup and timeslot, and check audio, IDs and the TX LED staying off.
3. TX into a dummy load: check burst keying (about 27.5 ms on per 60 ms) on
   a scope or SDR.
4. TX to a hotspot: check the call appears with the right ID and talkgroup.

## 2.8 System Fusion

`protocols/YSF/` holds the frame coding (`Fich`, `Coding`, `FrameEncoder`,
`FrameDecoder`) and the C4FM modem (`Modulator`, `Demodulator`). The
convolutional code and Golay(24,12) are those of M17, and the demodulator
uses the M17 correlator, synchronizer, clock recovery and deviation
estimator. `OpMode_YSF` joins the modem to the DMR codec thread: the voice
channel carries the 49 bits of an AMBE+2 frame, converted to and from the
DMR frame the vocoder uses (`Coding::encodeVoice()`, `decodeVoice()`).
The radio is set up as for M17. Tests: `YSF Frame Test`, `YSF Modem Test`.

## 3. Data Modes (current status in MDUV380_DATA_MODES.md)

Protocol code is portable and host-tested; each mode has an OpMode that
connects it to the radio:

```
openrtx/src/protocols/data/rtty.c, rtty_sms.c   ITA2 AFSK, SMS envelope
openrtx/src/protocols/data/pocsag*.c            POCSAG codec and NRZ modulator
openrtx/src/protocols/data/ax25*.c, aprs.c      AX.25 framing, AFSK mod/demod, APRS
openrtx/src/protocols/data/cw.c                 Morse pulse encoder
openrtx/src/protocols/data/ook.c                fixed-code OOK pulse encoder
openrtx/src/protocols/data/sstv.c               Martin M1 encoder
openrtx/src/protocols/data/sms_history.c        inbox ring in external flash
openrtx/src/rtx/OpMode_{RTTY,POCSAG,APRS,CW,OOK,SSTV}.cpp
```

* OOK and CW carrier keying hand a pulse list to `radio_ookTransmit()`,
  which keys the PA from the TIM5 interrupt in `radio_UV3x0.cpp`.
* SSTV streams the live framebuffer through `gfx_getPixel()` or a colour-bar
  table, read per sample through the encoder's pixel callback.
* FLEX and ERMES remain unimplemented.

## 4. Build and flash

```bash
# build (devcontainer)
sudo docker run --rm -v "$PWD":/src -w /src ghcr.io/openrtx/openrtx-devcontainer:latest \
  bash -c "git config --global --add safe.directory '*' && \
           meson setup --cross-file cross_cm4.txt build_cm4 && \
           meson compile -C build_cm4 openrtx_mduv3x0p_wrap && \
           chown -R $(id -u):$(id -g) build_cm4"

# flash (radio in bootloader mode: PTT + top side button at power-on)
sudo docker run --rm --privileged -v /dev/bus/usb:/dev/bus/usb -v "$PWD":/src -w /src \
  ghcr.io/openrtx/openrtx-devcontainer:latest \
  radio_tool -d 0 -f -i build_cm4/openrtx_mduv3x0p_wrap
```
