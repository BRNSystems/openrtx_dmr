# openambe

AMBE+2 (DMR, 3600x2450) vocoder from free software, used on the MD-UV3x0.
The OpenRTX glue is `platform/drivers/audio/ambe_open.cpp`.

Taken from [OpenDMR](https://github.com/MW0MWZ/OpenDMR), commit
`d28164b39ba4d91ad5948ff22707937f8944f70f`, which packages:

- `decoder/`: the mbelib-neo decoder (arancormonk, based on mbelib by
  Pavel Yazev), GPL-2.0-or-later, with PFFFT (Julien Pommier, FFTPACK
  licence, `LICENSES/LicenseRef-PFFFT.txt`). The unused `fftpack.c` is left
  out.
- `encoder/`: the OP25 MBE encoder (Max H. Parke KA1RBI) and IMBE vocoder
  (Pavel Yazev), GPL-3.0-or-later, with the Golay coder of Jonathan Naylor
  G4KLX, GPL-2.0-or-later.

The decoders of D-STAR and of P25 Phase 1, which OpenDMR leaves out, come from
the origin of its decoder, [mbelib-neo](https://github.com/arancormonk/mbelib-neo),
commit `f7b04d6fde7e17ab5029c65bc94a0804f005ac24`, GPL-2.0-or-later:

- `src/ambe/ambe3600x2400.c`, `src/internal/ambe3600x2400_const.h` (D-STAR)
- `src/imbe/imbe7200x4400.c`, `src/internal/imbe7200x4400_const.h` (P25).
  Not built yet: the framing of the voice is missing, `docs/specs/p25.md`.

OpenDMR's own wrapper (`opendmr.cpp`) is not used: it expects frames in
canonical order and packs the encoder's parameters by field length, not in
the AMBE+2 bit order of `encode_49bit()`.

## Changes for OpenRTX

Each one is marked `OpenRTX:` in the source.

- `decoder/mbe_compiler.h`: `MBE_THREAD_LOCAL` can be overridden; the build
  defines it empty, there is one decoder and no thread-local storage.
- `decoder/ambe3600x2450.c`: the DCT cosine cache is packed (7 KB instead of
  23 KB) and allocated on the heap by `mbe_allocAmbe2450Cache()`, instead of
  sitting in `.bss`.
- `decoder/mbelib.c`, `mbelib.h`: `mbe_initResources()` and
  `mbe_freeResources()` allocate and free the cache and the FFT plan
  explicitly; the plan is no longer allocated lazily.
- `decoder/mbelib.c`, `mbe_math.h`: the harmonic phases (eq 139) and the
  `cosf()`/`sinf()` arguments are wrapped to [-pi, pi]. Unwrapped, the phase
  grew every frame and the slow large-argument reduction of the libm made the
  decoder slower the longer a call lasted: up to 29 ms per 20 ms frame.
- `encoder/basic_op_inline.h` (new), `basic_op.h`, `basicop2.cc`: the most
  used ETSI basic operators are inline, with the Cortex-M4 saturating
  instructions, instead of a call into `basicop2.cc` each; the encoder took
  about 35 ms per 20 ms frame. Same results as the reference, checked on
  1186 edge cases; `Overflow` and `Carry` are no longer set by them, nothing
  reads them.
- `encoder/mbeenc.cpp`, `mbeenc.h`: `MBEEncoder::encode_dmr_frame()`, from
  PCM to a frame in DMR air order; the constructor no longer keeps a 2.6 KB
  `mbe_parms` on the stack.
- `encoder/mbeenc.cpp`: the scrambling of the second Golay word is computed.
  The table of OpenDMR had 248 of 4096 entries and wrong values, so that every
  receiver got wrong bits there; `tests/unit/ambe_voice.cpp` checks it.
- `encoder/cgolay24128.cpp`: the Golay code words are made from 12 rows
  instead of read from two tables of 16 KB; compared with all 4096 entries of
  both. `decoder/ecc.c`: the decoder searches the wrong data bits instead of
  reading them from a table of 4 KB; compared with all 2048 entries. At most
  300 short steps, only for a word with wrong data bits.
- `decoder/ambe3600x2450_const.h`: the tables are in the image once, not once
  for the decoder and once for the encoder.
- `decoder/ambe3600x2400.c`, `ambe3600x2400_const.h` (D-STAR): the cosines come
  from the cache of the 3600x2450 decoder, `struct mbe_dct_cache` in
  `decoder/ambe_common.h`; the tables are in the image once, for decoder and
  encoder; a tone frame is no longer overwritten with silence.
- `encoder/mbeenc.cpp`, `mbeenc.h`: `MBEEncoder::encode_dstar_frame()`, from
  the `dstar` branches of `ambe_encoder.cc` and from `encode_dstar()` of
  `p25p2_vf.cc` of [OP25](https://github.com/boatbod/op25), commit
  `3fbe8120ed38f4261cfd7c9b62d25d6e5a03d787`, GPL-3.0-or-later. The gain takes
  the previous frame into account and b[8] has four bits, as the decoder has
  it.
- `decoder/ambe3600x2400_const.h`, `ambe3600x2450_const.h`: counts and flags
  are bytes, and the vectors of D-STAR, which have only 44 and 104 different
  numbers, are one byte each into a list of them, 10 KB less. The numbers are
  the same, checked by `tests/unit/ambe_voice.cpp`; `encoder/mbeenc.cpp` reads
  both forms with `nearest()`.

## Patents

AMBE+2 is DVSI's technology. Some of its patents may still be in force where
the firmware is used; check before distributing it.
