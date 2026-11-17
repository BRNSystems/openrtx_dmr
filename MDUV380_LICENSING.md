<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
SPDX-License-Identifier: GPL-3.0-or-later
-->

# MD-UV3x0 Branch Licensing Audit

State of the `mduv3x0p` branch on 2026-11-17, at commit `73ff07a4` plus the
uncommitted work of that day. The tree is GPL-3.0-or-later; this lists what is
not, or may not be.

Two different questions:

- **Making the repository public** publishes every commit, not only the
  current tree. A file deleted in a new commit is still in the history.
- **Distributing firmware** publishes what is compiled into the binary.

## Blocks making the repository public

These files are, or were, under the OpenGD77 licence, which forbids
commercial use and is not GPL compatible; their headers say they must not be
distributed. All four entered the history in commit `42017e1a` ("DMR: add a
DMR voice mode for the MD-UV3x0") and are in every commit since.

| File | What it is | Still needed |
|---|---|---|
| `platform/drivers/baseband/dmr_UV3x0.cpp`, up to commit `73ff07a4` | The DMR link layer, derived from the 2026 OpenGD77 MD-UV380 release. **Replaced on 2026-11-17** (uncommitted): the current file is GPL, see [The DMR link layer](#the-dmr-link-layer); the old versions remain in the history | The old versions: no |
| `platform/drivers/audio/ambe_tyt.c` | Glue that called the TYT codec image in flash. **Removed on 2026-11-17** (uncommitted), still in the history | No |
| `platform/drivers/audio/ambe_tyt_tables.h` | The TYT codec's initial state images and the frame tables, from OpenGD77 `codec.c`. **Removed on 2026-11-17**, still in the history | No |
| `scripts/merge_ambe_codec.py` | Decrypted the official TYT MD-9600 firmware and copied its proprietary AMBE codec into our image. Holds the MD-9600 XOR key, copied from OpenGD77's `opengd77_stm32_firmware_loader.py`, whose OpenGD77 changes state no licence. **Removed on 2026-11-17**, still in the history | No |

Where the history is now:

- `origin`: `gitea@brn.systems:BRNSystems/openrtx_dmr.git`
- `upstream`: `https://github.com/BRNSystems/openrtx_dmr.git`. On 2026-11-17
  it returned 404 to an anonymous request, so it is private. Its
  `mduv3x0p` branch is at `73ff07a4` and contains all four files. Switching
  it to public would publish them.

To make the repository public, the restricted versions have to be removed
from the history, not just from the tree:

1. Commit the GPL `dmr_UV3x0.cpp` and the removal of the TYT codec path
   (the three other files, the `ambe_codec` and `ambe_donor` options and the
   merge step in `meson.build`, all done on 2026-11-17).
2. Rewrite the history so that no commit holds a restricted version. For the
   three TYT files `git filter-repo --invert-paths --path <file>` removes
   them. `dmr_UV3x0.cpp` has to stay, so its old versions must go another
   way: for example squash the branch into commits that start from the GPL
   version, or replace the file's contents in every old commit with the GPL
   version (`git filter-repo` with a blob callback). Then push to a new
   public repository rather than switching the old one. Copies of the old
   history (both remotes, local clones) still hold the files and stay
   private.

Not in the history, and not to be added: `platform/drivers/audio/ambe_codec.bin`,
the decrypted TYT codec (298 KB). It is ignored by `.gitignore` and was never
committed, and nothing uses it any more. It does travel with a copy of the
working directory: delete it before sharing one. The build directories held
images with the codec merged in (`build_cm4_tyt/`, `build_cm4/*_dmr_bin`);
those were deleted on 2026-11-17.

## The DMR link layer

Since 2026-11-17 `platform/drivers/baseband/dmr_UV3x0.cpp` is
GPL-3.0-or-later. Its link layer logic (slot state machine, timeslot
tracking, link control, repeater wake-up) follows the GPL-era OpenGD77
HR_C6000 driver by Kai Ludwig and Roger Clark, from before the project was
relicensed: `firmware/source/hardware/HR-C6000.c` of
<https://github.com/open-ham/OpenGD77>, commit `b843c1f`, whose header
reads "either version 2 of the License, or (at your option) any later
version". Register values come from that file or from the OpenRTX HR_C6000
driver; the threading, PA and RF switching and the OpenRTX interface are
OpenRTX code. Nothing that exists only in the 2026 OpenGD77 release is
carried over; where the 2026 driver did more, the GPL logic or our own
replaces it:

- timeslot tracking: the GPL agree/disagree count instead of the 2026 lock;
- no silence insertion for missing frames, no muting after an abnormal exit;
- on simplex, PTT during a call transmits once the call ends;
- back to RX on the timeslot interrupt after the last burst, instead of a
  29 ms timer.

The GPL-era README adds "intended for Amateur Radio and educational use
only"; that is not part of the licence terms, and GPL-2.0 section 6 allows no
further restrictions.

## Blocks distributing firmware

- The old `dmr_UV3x0.cpp` was compiled into every MD-UV3x0 image built up to
  commit `73ff07a4`: do not distribute those images.
- The TYT codec: in images built before 2026-11-17 with the codec image
  present. Current images contain no TYT code.
- AMBE+2 is DVSI's technology. Some of its patents may still be in force; the
  open vocoder in `lib/openambe` is free software but carries no patent
  grant. Check before distributing images with DMR voice.

## Missing licence headers

The `reuse` CI stage fails on these. They are not known to be restricted, they
only lack the header:

- `scripts/rtxc_editor.py`
- `scripts/test_rtxc_editor.py`

## Facts taken from OpenGD77

Our own code, with hardware values taken from the 2026 OpenGD77 release and
the source cited:
the AT1846S DMR register table (`AT1846S_UV3x0.cpp`), the TX power factors and
the +3 kHz DMR TX offset (`radio_UV3x0.cpp`, `tx_power.c`), the pin
assignments (`platform/targets/MD-UV3x0/pinmap.h`), the calibration layout
(`nvmem_MDx.c`) and the I2S frame-start wait (`stm32_i2s.cpp`). Register
values and pin numbers describe the hardware and are low risk; no OpenGD77
code is copied into these files. Comments such as "as OpenGD77 does" in
`OpMode_DMR.cpp` and `dmr_codec.c` (formerly `ambe_codec.c`) describe
behaviour, not copied code.

## References for DMR2 and DMR SMS

`codec2_dmr.h`, `dmr_sms.c`, the DMR CRC-32 and the data bursts in
`dmr_UV3x0.cpp` are our own code. The formats were written from ETSI TS
102 361 and checked against MMDVMHost (GPL-2.0-or-later), SDRTrunk
(GPL-3.0-or-later), DSD-FME (GPL-2.0-or-later) and ok-dmrlib
(AGPL-3.0). No code is copied from them. `tests/unit/dmr_sms.cpp` uses
ok-dmrlib's captured traffic and protocol bytes as test data.

## References for System Fusion

`protocols/YSF/` is our own code. The formats were written from MMDVMHost
(GPL-2.0-or-later), MMDVM (GPL-2.0-or-later) and MMDVM_CM
(GPL-2.0-or-later); no code is copied from them. `tests/unit/ysf_frame.cpp`
uses the DMR and YSF silence frames of MMDVM_CM as test data, and
`YSF/DSP.hpp` the filter of MMDVM, `rcosdesign(0.2, 8, sps, 'sqrt')`,
generated again.

## Fine

- Everything else the branch adds is GPL-3.0-or-later.
- `ook.c`, `pocsag.c` and their headers and tests: `Apache-2.0 AND
  GPL-3.0-or-later`, ported from the author's own projects. Apache-2.0 code
  can be used in GPL-3 software.
- `lib/openambe`: GPL-2.0-or-later (mbelib-neo, G4KLX Golay),
  GPL-3.0-or-later (OP25), PFFFT under its FFTPACK licence
  (`LICENSES/LicenseRef-PFFFT.txt`). See `lib/openambe/README.md`.
- From upstream OpenRTX, not this branch: `scripts/bin2sgl.py`
  (BSD-3-Clause, from OpenGD77) and the ST USB stack
  (`LicenseRef-MCD-ST-Liberty-SW-V2`).

## Next steps

1. Test the GPL link layer and the open vocoder on air.
2. Add GPL-3.0-or-later headers to the two `rtxc_editor` scripts.
3. Delete the local `ambe_codec.bin`.
4. To publish: rewrite the history as above.
