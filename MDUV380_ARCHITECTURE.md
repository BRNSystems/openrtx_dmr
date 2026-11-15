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
hardware background are in `MDUV380_SIGNAL_PATHS.md`.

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
        ├── openrtx/include/core/ambe_codec.h   AMBE frame queue + codec thread
        │       └── platform/.../ambe_tyt.c     calls into the TYT codec blob  ← replaceable
        └── openrtx/include/interfaces/dmr.h    hardware-agnostic DMR link API
                └── platform/drivers/baseband/dmr_C6000.cpp
                        HR_C6000 DMR state machine, interrupts, PA keying
```

* `dmr.h` is the only thing `OpMode_DMR` knows about the hardware: configure
  (own ID, destination talkgroup, colour code, timeslot), start/stop RX and
  TX, exchange 27-byte voice frames (3 × 9-byte AMBE), and read the last
  received source and destination IDs.
* The codec sits behind `ambe_codec.h`, built like `core/audio_codec.c` (the
  Codec2 one): a high-priority thread with a 16 kB stack, a bounded frame
  queue, `startEncode(path)` / `startDecode(path)` on an audio path. Swapping
  in a free vocoder means replacing `ambe_tyt.c` only.
* Nothing DMR-specific goes into the generic `rtxStatus_t` beyond what
  `rtx_configure` already carries; DMR channel data (`dmrInfo_t`: colour
  code, timeslot, contact) already exists in `cps.h`.

### 2.2 HR_C6000 driver (`dmr_C6000.cpp`)

Follows OpenGD77's `HR-C6000.c`, reduced to group voice calls:

* **Init / mode switch:** OpenGD77's DMR init sequence (PLL, sync patterns,
  page 1 auxiliary registers, reg 0x10 = 0x6B for DMR Tier II timeslot mode,
  interrupt masks 0x81 = 0x19), with the source of each value cited.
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
* **RX state machine:** IDLE → RX_1 ⇄ RX_2 → RX_END, with OpenGD77's timeslot
  agree/disagree locking (lock after 6 agreeing slots, resync after 4
  disagreements), colour-code and CRC checks, terminator detection, and
  timeouts (20 slots idle, 13 slots in RX).
* **TX state machine:** TX_START_1…5 (voice LC header, sent three times),
  then TX_1 / TX_2 alternating with voice frames A–F, then TX_END_1/2
  (terminator with LC). In repeater mode, TX waits for the repeater's
  timeslot and uses the opposite slot timing; repeater wake-up
  (REPEATER_WAKE_1…3) is included.
* **Left out of the proof of concept:** hotspot mode, private calls, talker
  alias, colour-code scanning, monitor mode, DMR data/SMS.

### 2.3 Codec plumbing

* **Flash layout:** the TYT codec is position-dependent, so the OpenRTX
  linker script for `mduv3x0p` (and `mduv3x0`) reserves 0x48BB0 bytes at
  `0x0807537C` (image offset 0x6937C from the 0x0800C000 load address). The
  OpenRTX image is ~237 kB, ending around 0x08046000, so there is room.
* **Entry points:** decode `0x08075954`, encode `0x080754AC`, encode ECC
  `0x08075864`; called with OpenGD77's register and stack layout
  (`codec_interface.c`), with the 0x7EC / 0x2000 / 0x100-byte working buffers
  and their initial contents, and the frame unpacking (`initFrame`, Golay
  decode). Each AMBE frame is 20 ms = 160 samples at 8 kHz, processed as two
  calls of 80 samples.
* **Merge step:** `scripts/merge_ambe_codec.py` (local only) pads the raw
  OpenRTX binary with 0xFF up to offset 0x6937C and appends the codec, before
  `radio_tool --wrap`. It refuses an image that would overlap the codec. The
  codec comes from one of two sources:
  * **embedded (default):** the decrypted image at
    `platform/drivers/audio/ambe_codec.bin`, ignored by git (`*.bin` in
    `.gitignore`, plus `.git/info/exclude`);
  * **donor:** `-Dambe_donor=/path/MD9600.bin` reads 0x48BB0 bytes at offset
    `0xC2C7C` of the official MD-9600 firmware and XOR-decrypts them with the
    MD-9600 key. Overrides the embedded image.

  With neither, the build is a plain FM/M17 image; `ambe_init()` finds no
  codec (the first word must be `0x4FF0E92D`) and DMR TX is refused.
* **Self-containment check:** tracing the code reachable from the three entry
  points found no calls outside the codec image and no fixed RAM addresses;
  it uses the FPU.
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

### 2.5 Test plan (on the radio)

1. Without the donor file: FM and M17 still work, DMR shows "codec missing".
2. With the codec merged: receive a local repeater or hotspot on a known
   talkgroup and timeslot, and check audio, IDs and the TX LED staying off.
3. TX into a dummy load: check burst keying (about 27.5 ms on per 60 ms) on
   a scope or SDR.
4. TX to a hotspot: check the call appears with the right ID and talkgroup.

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
