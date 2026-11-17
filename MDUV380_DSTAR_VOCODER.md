<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# MD-UV3x0: Where to Get the D-STAR Vocoder

D-STAR voice is AMBE 3600x2400, an older mode than the AMBE+2 3600x2450 of
DMR and System Fusion. `lib/openambe` only has 3600x2450: OpenDMR packaged a
DMR-only subset of its two upstreams. Both upstreams have the D-STAR mode.
This note records where to take it from, what to change, and what to check.
Nothing has been imported yet.

## Decoder: mbelib-neo

- Repository: https://github.com/arancormonk/mbelib-neo
- Commit: `f7b04d6fde7e17ab5029c65bc94a0804f005ac24` (2025-12-15,
  "ci: fix checks").
- Licence: GPL-2.0-or-later, as the decoder already in `lib/openambe`.
- Files:
  - `src/ambe/ambe3600x2400.c` (731 lines)
  - `src/internal/ambe3600x2400_const.h` (692 lines)

### Why this commit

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

### Fit with `lib/openambe`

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

## Encoder: OP25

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

## Tests to write after importing

- Round trip: PCM tone → `encode_dstar()` → decoder → PCM, the tone's
  frequency kept, as `tests/unit/codec2_dmr.cpp` does for DMR2.
- Silence: MMDVMHost's `DSTAR_NULL_AMBE_DATA_BYTES` (`DStarDefines.h`,
  `9E 8D 32 88 26 1A 3F 61 E8`) must decode to silence, and encoding
  silence should give it back.
- A captured D-STAR voice frame of known content, if one can be found with
  its audio; none was looked for yet.

## The rest of D-STAR is our own code

References only, as for System Fusion:

- Frames: MMDVMHost (https://github.com/g4klx/MMDVMHost, `DStarDefines.h`,
  `DStarHeader.cpp`, `DStarSlowData.cpp`): header of 41 bytes with a
  CRC-CCITT, voice frames of 72 bits of AMBE and 24 bits of slow data, a
  sync every 21 frames.
- Header FEC and GMSK modem: MMDVM (https://github.com/g4klx/MMDVM,
  `DStarTX.cpp`, `DStarRX.cpp`): rate 1/2 convolutional code, 660-bit
  interleaver, scrambler; GMSK at 4800 bit/s, BT 0.5.
- The radio side would be that of M17 and System Fusion: `_mod` builds only.

## Patents

As for AMBE+2 (`lib/openambe/README.md`): AMBE is DVSI's technology, and
some of its patents may still be in force where the firmware is used.
