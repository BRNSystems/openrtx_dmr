<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# MD-UV3x0: Plan for Further Modes

What could be added to the MD-UV3x0 after System Fusion, and where to take
it from. Nothing here is implemented or imported yet.

What the radio can do sets the limits (see
[MDUV380_DATA_MODES.md](MDUV380_DATA_MODES.md), Signal Paths):

- **TX:** any FM baseband the MCU makes, through the HR_C6000 line in, with
  the PWM and modulator compensation of M17 and POCSAG. FM only: no SSB, no
  AM.
- **RX:** the discriminator, sampled by the MCU, on the `_mod` builds only.
  The stock radios receive nothing in software; there, a mode can only be
  sent.
- **Bands:** 136–174 MHz and 400–480 MHz; IF filter of 25 kHz at most.
- **Voice codecs at hand:** AMBE+2 3600x2450 (`lib/openambe`, DMR, System
  Fusion DN), Codec2 (M17, DMR2), and the IMBE encoder of OP25, already in
  `lib/openambe/encoder` but unused.

Every mode below follows System Fusion: protocol code of our own in
`openrtx/src/protocols/`, written from the references named, with unit tests
and a loopback through its modem, then an OpMode, the radio setup, the UI and
the docs, each its own commit.

## 1. D-STAR

Digital voice of ICOM, still common on repeaters and on MMDVM hotspots.

### Air interface

From MMDVMHost (https://github.com/g4klx/MMDVMHost, `DStarDefines.h`,
`DStarHeader.cpp`, `DStarSlowData.cpp`) and MMDVM
(https://github.com/g4klx/MMDVM, `DStarTX.cpp`, `DStarRX.cpp`):

- **Modulation:** GMSK, 4800 bit/s, ±1.2 kHz. MMDVM shapes the bits with a
  Gaussian filter of 15 taps at 24 kHz (`GAUSSIAN_0_35_FILTER`), levels
  ±841 against ±1362 for DMR. A new two-level modem; the clock recovery and
  correlator of M17 can be reused, as for System Fusion.
- **Start:** bit sync `0xAA` repeated, then the frame sync `EA A6 0`
  (15 bits).
- **Header:** 41 bytes (flags, RPT2, RPT1, YOUR, MY callsign and suffix),
  with a CRC-CCITT; rate 1/2 convolutional code (K = 3), interleaved over
  660 bits and scrambled (`INTERLEAVE_TABLE_TX`, `SCRAMBLE_TABLE_TX` in
  `DStarTX.cpp`).
- **Voice:** frames of 12 bytes every 20 ms: 9 bytes of AMBE 3600x2400 and
  3 bytes of slow data. Every 21st frame carries the sync `55 2D 16` in the
  slow data instead.
- **End:** `55 55 55 55 55 55 55 55 55 55 C8 7A`.
- **Slow data:** scrambled with `70 4F 93`; carries a 20-character text
  message, the header again, GPS (D-PRS) and fast data.

### Work, in commits

1. lib/openambe: the AMBE 3600x2400 decoder and the D-STAR path of the
   encoder (below).
2. core: a D-STAR vocoder (`struct vocoder_ops`) for the DMR codec thread,
   as `codec2_dmr.c` is for DMR2.
3. protocols: header coding, voice frames, slow data, with tests on
   MMDVMHost's null frames.
4. protocols: GMSK modulator and demodulator, with a loopback test.
5. rtx: `OpMode_DSTAR`; drivers: radio setup as M17; ui, core host link,
   scripts, docs.
6. Later: the slow-data text as a messenger transport (20 characters), and
   D-PRS positions.

Settings to add for it: own callsign suffix, YOUR (`CQCQCQ` by default),
RPT1 and RPT2 for repeater use. Appended to `settings_t`, never inserted.

### Vocoder decoder: mbelib-neo

- Repository: https://github.com/arancormonk/mbelib-neo
- Commit: `f7b04d6fde7e17ab5029c65bc94a0804f005ac24` (2025-12-15,
  "ci: fix checks").
- Licence: GPL-2.0-or-later, as the decoder already in `lib/openambe`.
- Files:
  - `src/ambe/ambe3600x2400.c` (731 lines)
  - `src/internal/ambe3600x2400_const.h` (692 lines)

#### Why this commit

`lib/openambe/decoder` came from OpenDMR, which does not say which commit of
mbelib-neo it took. Comparing `ambe_common.c`, `mbe_unvoiced_fft.c`,
`ecc.c`, `ambe3600x2450.c` and `mbelib.c` with every commit of mbelib-neo,
`f7b04d6` is the closest: 151 differing lines in all, which include the
OpenRTX changes listed in `lib/openambe/README.md`. Its 3600x2400 decoder
therefore matches the 3600x2450 one we have.

Do not take the current upstream: `ambe3600x2400.c` has since been rewritten
(1286 lines) around new internals (`mbe_repeat.h`, `mbe_result.h`,
`mbe_tone.h`, `mbe_validation.h`, `mbe_pcm_convert.h`) that the snapshot
does not have.

#### Fit with `lib/openambe`

- Includes `ambe_common.h`, `mbe_compiler.h`, `mbelib-neo/mbelib.h`: the
  last becomes `mbelib.h`. The prototypes are already in our `mbelib.h`
  (`mbe_eccAmbe3600x2400C0()`, `mbe_eccAmbe3600x2400Data()`,
  `mbe_decodeAmbe2400Parms()`, `mbe_demodulateAmbe3600x2400Data()`); only
  the file defining them was left out.
- The table names do not collide with those of the 2450 decoder: the 2400
  header defines `AmbePlus*`, the 2450 one `Ambe*`.
- Memory: the file keeps a thread-local DCT cosine cache, `struct
  ambe_dct_cache` with `ri_cos` and `idct_cos`, in `.bss`. That is the
  23 KB cache that `lib/openambe` already had to pack (7 KB) and move to the
  heap for 3600x2450 (`mbe_allocAmbe2450Cache()`). Do the same here. The
  cosines follow the same formulas in both decoders: check, and if so share
  one cache instead of two.
- Mark each change `OpenRTX:` and list it in `lib/openambe/README.md`, as
  for the existing files.

### Vocoder encoder: OP25

- Repository: https://github.com/boatbod/op25, branch `master`.
- Licence: GPL-3.0-or-later (Max H. Parke KA1RBI), as the encoder already in
  `lib/openambe`.
- Files, under `op25/gr-op25_repeater/lib/`:
  - `ambe_encoder.cc`, `ambe_encoder.h`: `encode_ambe(..., bool dstar, ...)`
    quantizes with the 2400 tables (`AmbePlus*`) when `dstar` is set, and
    finishes with `mbe_dequantizeAmbe2400Parms()`; `set_dstar_mode()`.
  - `p25p2_vf.cc`: `encode_dstar()` and `decode_dstar()`, the D-STAR
    frame: `m_list` reorders the 48 parameter bits, `u0` and `u1` become
    Golay(24,12) words, `u1` scrambled with `pr_n[u0]`, then `d_list`
    interleaves the 72 bits (`alt_d_list` for the alternative interleave).

`lib/openambe/encoder/mbeenc.cpp` is this encoder with only its DMR path
kept (`set_dmr_mode()`, `encode_dmr_frame()`). Port the `dstar` branches of
`encode_ambe()`, then `encode_dstar()` and `decode_dstar()`, rather than
importing OP25 files whole. Points to check:

- `mbe_dequantizeAmbe2400Parms()` is OP25's own; the snapshot decodes
  parameters with `mbe_decodeAmbe2400Parms()`, which the DMR path already
  uses in its 2450 form. Use that, as the DMR path does.
- `pr_n` is a 4096-entry table. Compute it instead, as
  `protocols/YSF/Coding.cpp` computes the DMR sequence, and check the result
  against every entry of the table, as was done for MMDVM_CM's
  `PRNG_TABLE`. D-STAR scrambles 24 bits, DMR 23.
- `decode_dstar()` gives the order to feed the decoder: received 72 bits,
  deinterleaved with `d_list`, then the `ambe_fr[4][24]` layout of
  `mbe_eccAmbe3600x2400C0()`.
- Speed: the encoder took about 35 ms per 20 ms frame before the optimised
  basic operators (`lib/openambe/README.md`). D-STAR uses the same speech
  analysis; measure with the `ambe open enc` timing of debug builds.

### Vocoder tests, after importing

- Round trip: PCM tone → `encode_dstar()` → decoder → PCM, the tone's
  frequency kept, as `tests/unit/codec2_dmr.cpp` does for DMR2.
- Silence: MMDVMHost's `DSTAR_NULL_AMBE_DATA_BYTES` (`DStarDefines.h`,
  `9E 8D 32 88 26 1A 3F 61 E8`) must decode to silence, and encoding
  silence should give it back.
- A captured D-STAR voice frame of known content, if one can be found with
  its audio; none was looked for yet.

## 2. NXDN

Mentioned only; more work later. Narrowband digital voice of Kenwood and
ICOM, also on MMDVM.

- 4FSK, NXDN48 (2400 symbols/s, 6.25 kHz) and NXDN96 (4800 symbols/s); MMDVM
  handles NXDN48.
- Voice is AMBE+2 3600x2450 in its EHR form: the vocoder is already here, as
  for System Fusion.
- The modem is that of System Fusion at half the symbol rate, with a
  different filter.
- References: MMDVMHost (`NXDN*.cpp`), MMDVM (`NXDNTX.cpp`, `NXDNRX.cpp`),
  MMDVM_CM (`NXDN2DMR`, `DMR2NXDN`).

## 3. P25 Phase 1

Mentioned only; more work later. Public-safety digital voice, also on MMDVM.

- C4FM at 4800 symbols/s: the System Fusion modem with another filter.
- Voice is IMBE 7200x4400. The encoder is in `lib/openambe/encoder` (OP25);
  the decoder is in mbelib-neo, at the commit named above for D-STAR.
- More coding than the other modes: NID with BCH(63,16), Golay, Hamming,
  Reed-Solomon, and the LDU1/LDU2 superframes.
- The IMBE decoder would also give System Fusion its VW (voice full rate)
  mode.
- References: MMDVMHost (`P25*.cpp`), MMDVM (`P25TX.cpp`, `P25RX.cpp`), OP25.
- Phase 2 is TDMA with H-DQPSK and H-CPM: not possible with this radio.

## 4. Simpler Modes

Modes the radio could send or receive with what it has: FM baseband out,
discriminator in on the `_mod` builds. "RX" always means `_mod` builds only.
Done modes are in [MDUV380_DATA_MODES.md](MDUV380_DATA_MODES.md).

| Mode | TX | RX | Notes |
|---|---|---|---|
| DTMF decoding | done | possible | Goertzel filters, already in `tests/unit`; digits to the messenger or host link |
| Single tone, 1750 Hz | possible | — | Repeater access burst; trivial |
| Selective calling, 5-tone (ZVEI, CCIR, EEA) and 2-tone | possible | possible | Tone sequences; caller ID for analog FM |
| MDC-1200 | possible | possible | Motorola ANI, 1200 bit/s MSK: caller ID on FM |
| FleetSync | possible | possible | Kenwood ANI, 1200 and 2400 bit/s FFSK |
| Hellschreiber | done | possible | Draw the received columns on screen |
| SSTV (Martin, Scottie, Robot) | Martin M1 done | possible | Received image scaled to 160×128, or sent to the PC |
| AX.25 9600 (G3RUH) | possible | possible | APRS and packet at 9600; needs the flat paths of M17 |
| FLEX paging | possible | possible | 2-FSK at 1600 bit/s, 4-FSK at 3200 and 6400 |
| dPMR | possible | possible | 4FSK 2400 symbols/s, AMBE+2: as NXDN |
| NOAA SAME/EAS alerts | — | possible | 520.83 bit/s AFSK on the weather channels, 162.400–162.550 MHz |
| Marine DSC | — | possible | 1200 bit/s FSK on channel 70, 156.525 MHz; receive only for an amateur |
| AIS | — | possible | GMSK 9600 bit/s, 161.975 and 162.025 MHz; the 25 kHz filter and the sampling rate need checking; receive only |
| NOAA APT images | — | limited | Needs about 34 kHz of FM bandwidth, the radio has 25; images to the PC only |

Not possible with this hardware: SSB modes (FT8, WSPR, PSK31 as used on HF),
AM (airband), OOK reception (no envelope detector), and modes needing more
than 25 kHz of bandwidth or linear modulation (TETRA, P25 Phase 2).

Licensing of the bands is the operator's: marine, AIS and weather channels
are receive-only for an amateur.

## Patents

As for AMBE+2 (`lib/openambe/README.md`): AMBE and IMBE are DVSI's
technology, and some of their patents may still be in force where the
firmware is used.
