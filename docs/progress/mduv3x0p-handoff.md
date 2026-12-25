<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
SPDX-License-Identifier: GPL-3.0-or-later
-->

# MD-UV380 Plus: resume handoff

Snapshot: 2026-12-25. This work is **not finished**. The main checkout is on
`mduv3x0p-features` and has unrelated uncommitted changes; preserve them.
The firmware integration is the separate Git branch `mduv3x0p` at `8d5d1e97`.
The branches have diverged. Nothing was pushed or merged into `master`.

The integration branch is currently checked out in
`.claude/worktrees/integration`. Its commits are in the shared Git repository,
so a future session can use the branch without relying on that directory.
The untracked `sessionbackuu.txt` in that worktree is pre-existing; preserve
it. Do not reset or discard any worktree.

## What is integrated

The integration includes the M3, M8, M10 and M11 adaptations, TX-inhibit and
FM tone-tail fixes, HR_C6000 stream-lifecycle fixes, W25Qx security-register
read bounds and protected recursive host-link removal. The latest additions:

| Commit | Change |
|---|---|
| `2f153cf5` | Snapshot the SSTV RX stack before thread exit |
| `8aaba946` | 16 kHz stall diagnostics, transient watchdog recovery and larger littlefs lookahead |
| `40f1b6c6` | Snapshot other registered stacks on normal thread exit |
| `d9e5f2d1` | Validate file-based codeplug imports and avoid deletion after skipped lines |
| `e52162dd`, `af77e3a9` | Robot 36/72 SSTV TX and line-pair chroma averaging |
| `7a25128b` | Read the embedded voice-prompt index from flash, freeing 1408 bytes of CCM |
| `ab962d98`, `8d5d1e97` | IMA ADPCM WAV recording/playback and partial-block preservation |

Several branches were adapted or squashed rather than merged verbatim. Branch
ancestry alone does not establish feature equivalence. The older
`mduv3x0p-features` branch also contains historical documentation commits not
individually reconciled against the integration branch.

## Still required

1. **SSTV versus PC audio:** the user wants PC audio cut off in SSTV mode, an
   on-screen incompatibility notice, and automatic resumption afterward.
   Neither cutoff nor notice is implemented. Both currently compete for one
   exclusive capture path. Stopping the USB loop joins its worker and frees
   its buffer, but STM32 `DmaStream::halt()` only pends an interrupt; DMA may
   still own that buffer. `audio_stream.c` can also terminate or reuse a slot
   while another thread is in `inputStream_getData()`. The handoff needs
   completion and ownership synchronization without blocking the RTX thread.
   Multiple approaches were investigated; no safe fix was committed.
2. **Native binary host-link configuration:** branch
   `copilot/hostlink-integration` contains candidate commits `befb5d0f` and
   `215c7aaa`, based on `ebef8fb0`. File-based import safeguards were already
   integrated separately. Do not merge or flash the binary candidate yet:
   its point-in-time TX checks race a PTT or host-TX transition before a VFO,
   settings, codeplug or file mutation completes. TX entry is spread across
   OpModes, UI events may be dropped, and there is no RTX configuration
   acknowledgment. A safe, nonblocking reservation must cover mutations and
   relevant raw NVM, filesystem and MTP writes without overriding `txDisable`
   or blocking the RTX thread.
3. **Hardware validation:** Robot SSTV TX, ADPCM recording/playback, extended
   stack snapshots, stall recovery, file import and flash-backed voice prompts
   have not all been functionally exercised on the radio. The cause of the
   original 16 kHz stall remains unproven. Imports remain nontransactional.
4. **Experimental M8/M9 chip modem:** `CONFIG_M17_CHIP` and `CONFIG_YSF_CHIP`
   are off by default. Normal HR_C6000 DMR and the modified radio's MCU M17/YSF
   paths remain enabled. The optional chip-enabled build has not been flashed
   or tested on air. Check mapping, deviation, timing, PA shutdown, FM-copy RX
   and mode changes before relying on it.
5. Reconcile the remaining historical branches and documentation where their
   adapted changes have not been independently checked. The repository-wide
   clang-format check has existing failures; it has not been declared clean.

### Host-link race reproducer

The candidate worktree currently has an uncommitted test in
`tests/unit/hostlink_fixed.cpp`; that worktree is session-local and may not
survive. To recreate it, make the `rtx_isTransmitting()` test stub return its
previous `false` value while setting the test's `transmitting` flag to `true`
immediately afterward. Record that flag in the `ui_hostVfoSet()` stub. Send a
valid `HOSTLINK_VFO_WRITE` and require `-EBUSY` or that the VFO was not written
while transmitting. The candidate fails this simulated interleaving. This
test does not cover all PTT, host-TX, filesystem and acknowledgment races.

The tested candidate also exists as detached integration commits `702ba16a`
and `3429bd4b`, but those are unsafe for the same reason. Do not mistake them
for the flashed integration head.

## Radio and backup

The modified Plus radio was flashed from `8d5d1e97` and booted successfully.
Host-link ping, FM RX status and stack reporting were checked. It was left at
433.500 MHz, nominal 1 mW, 25 kHz, before entering USB Files mode. The DFU
leave command returned a disconnect error after reboot, but the radio booted.
No firmware newer than `8d5d1e97` has been flashed.

The radio is currently in MTP/USB Files mode. It is mounted on the PC; serial
host-link commands are unavailable until USB Files is exited with Back on the
radio. Do not format storage or overwrite settings to regain access.

The double-read verified backup is at
`../mduv390-backups/2026-12-25-complete/` relative to the repository root.
It was made after an initial flash; separately saved pre-flash calibration
prefixes and settings sector matched. It is not a backup of later filesystem
changes.

The user authorized brief low-power ISM-band radio and USRP tests. A radio TX
at nominal 1 mW was detected by the USRP; its reported peak was about
-24.4 dBFS against -71.8 dBFS median noise. The roughly -200 Hz offset is
relative to an uncalibrated SDR tune, not an absolute measurement. SDR-to-radio
FM reception was inconclusive. Power, frequency, occupied channel, regulatory
compliance and interoperability are not calibrated or established.

## Comparison audio

Six mono Joyride WAV files are in the radio's `/music` directory:

| File | Format | Duration |
|---|---|---:|
| `joyride8_pcm_45s.wav` | 8 kHz 16-bit PCM | 45 s |
| `joyride16_pcm_45s.wav` | 16 kHz 16-bit PCM | 45 s |
| `joyride8_ulaw.wav` | 8 kHz mu-law | Full |
| `joyride16_ulaw.wav` | 16 kHz mu-law | Full |
| `joyride8_flac_adpcm.wav` | 8 kHz 4-bit IMA ADPCM | Full |
| `joyride16_flac_adpcm.wav` | 16 kHz 4-bit IMA ADPCM | Full |

The user asked to leave a few MB free: MTP reported 4,354,048 bytes available.
The PCM samples were shortened; full conversions remain in `~/Documents`.
The ADPCM files use the radio's required 84-byte blocks. FFmpeg decoded all
six formats, and all uploaded files were read back and compared byte-for-byte.
Playback quality on the radio has not been verified.

## Builds and tests

In the integration worktree, the configured Linux build ran
`meson test -C build_linux --print-errorlogs` inside the OpenRTX devcontainer:
107/107 passed, including the Catch2 self-test. `python3 scripts/test_rtxctl.py`
passed 134 tests. Focused voice-prompt, recorder, ADPCM, settings and SSTV
tests passed. The normal and experimental Plus-mod firmware builds passed.

The normal image used 63,872 of 65,536 bytes of CCM, leaving 1,664 bytes. The
experimental chip-enabled image used 64,120 bytes, leaving 1,416. CCM is
separate from the main SRAM used for the heap and framebuffer.

The Miosix compiler is available in
`ghcr.io/openrtx/openrtx-devcontainer:latest`. A build directory configured
with an absolute host path must be mounted at that same path inside the
container; otherwise Meson may reject it as being outside `/src`. For a fresh
worktree, configure with `cross_cm4.txt`, then build
`openrtx_mduv3x0p_mod_wrap`. Never flash the non-mod image to this modified
radio by accident.
