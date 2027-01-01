<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Voice Recorder

Part of M11 ([flash-files.md](flash-files.md)). Written for the branch
`voice-recorder`; nothing in it comes from a reference project: the file
format, the buffer and the thread are our own design on top of `core/fs.h`,
`core/audio_codec.h` and `core/dmr_codec.h`.

## Behaviour
- Records voice as encoded frames into files of the littlefs volume, under
  `/rec/`. Encoded sources are stored as they come, never decoded or
  re-encoded, whatever the format settings say:
  - M17: the Codec2 3200 frames of the stream, as received or sent (two
    8-byte frames per 40 ms M17 frame).
  - DMR: the AMBE+2 voice frames as they cross the DMR link layer, 9 bytes
    per 20 ms (layout of `interfaces/dmr.h`, `DMR_VOICE_FRAME_BYTES`).
  - DMR2 (Codec2 in DMR frames): the Codec2 3200 bytes of each frame; the
    CRC byte of the DMR2 frame is not stored.
  - System Fusion, V/D mode 2 (DN): its voice is the AMBE+2 of DMR, 9 bytes per
    20 ms, five frames each 100 ms. The callsign in the header is the one known
    at the first voice frame; an over joined late has none. The other Fusion
    voice types are neither played nor recorded. There is no send in this mode:
    a relay does not record overs there, and the file can be sent in DMR.
  - FM (raw audio): the received audio while the squelch is open, and with
    `rec_fmTx` the own FM transmission, in the format of `rec_fmFormat`.
  - Microphone memo (raw audio): the microphone, in the format of
    `rec_memoFormat`, while the radio does not transmit.
- **Formats** of the raw sources, chosen for each (`rec_fmFormat`,
  `rec_memoFormat`): Codec2 3200 (`.c2`, 400 B/s), AMBE+2 (`.amb`, 450 B/s,
  where the DMR codec is free) or WAV (`.wav`) in the encoding of
  `rec_wav_format`: 16-bit PCM (16 KB/s at 8 kHz), IMA ADPCM (4.2 KB/s)
  or µ-law (8 KB/s). The WAV files play on any PC. Picking the codec
  of the digital mode you will send in (Codec2 for M17, AMBE+2 for DMR)
  makes a recording that can be sent as it is.
- **Direction** (`rec_auto` for auto record, `rec_manualDir` for a manual
  recording): RX, TX or both. TX is the radio's own overs: M17, DMR and,
  with `rec_fmTx`, FM.
- **Own FM TX** is recorded only with `rec_fmTx` (off): the FM transmit
  audio then goes microphone to MCU to transmitter, because on MD-UV3x0
  the microphone cannot feed the transmitter and the MCU at once
  (`audio_MDx.cpp` path matrix). Built (`recorder-fm-tx`): the audio loop
  (`core/audio_loop.h`) reads the microphone at 8 kHz, filtered as the
  Codec2 encoder filters it, hands each 20 ms block to the recorder
  (`recorder_fmTxBlock()`) and writes it at 48 kHz (straight lines between
  the samples) to the PWM, which feeds the HR_C6000 line input; the chip
  still pre-emphasises it, and Settings > FM > Mic gain still sets its
  level. A vocoder cannot share the microphone with the loop, so with a
  Codec2 or AMBE+2 FM format the own overs are recorded as WAV in the
  `rec_wav_format` encoding. If
  the loop cannot start, the over goes microphone to transmitter as before
  and is not recorded. `CONFIG_FM_TX_MCU`: MD-UV3x0 and Linux (where the
  transmitter is the file `/tmp/tx.raw`). The deviation is to be checked
  on the radio.
- **Auto record** (setting, off by default): every over of an enabled
  mode (FM, M17, DMR/DMR2, one setting each) in the chosen direction
  becomes one file. A file ends when the over ends: no frame for the hang
  time (setting), or a frame of another call (other mode, direction,
  source or destination).
- **Manual record** (UI, host link): one file for everything the current
  mode carries in the direction of `rec_manualDir`, until stopped. Calls
  do not split it; gaps between overs are not stored. **Pause** holds the
  file open and takes no frames until resumed, except that an unfinished
  ADPCM block ends its file and the next segment starts another.
- **Playback** of a file to the speaker, from the Recorder screen or from
  Files (Enter on a `.c2`, `.amb` or `.wav`): Codec2 files through
  `codec_*` (the Codec2 codec thread), AMBE+2 files through `dmrCodec_*`
  with `ambe_ops`, WAV files (8 or 16 kHz mono, PCM, µ-law or ADPCM)
  straight to an output stream. Pause and resume; next and previous
  recording.
- **Send** an encoded file over the air, as it is (a WAV and FM: below; behind the TX
  lock, tested only with the user's approval): in M17 the Codec2 frames
  of a `.c2` file as the stream's payload (two frames per M17 frame), in
  DMR the AMBE+2 frames of an `.amb` as the voice frames of the burst, in
  DMR2 the frames of a `.c2`. The OpMode takes the frames from the file
  instead of its encoder and the microphone; the call (destination, talk
  group, colour code, timeslot) is the channel's. TX is held for the file
  and ends at its end, at PTT, or at the TX timeout. A file of another
  codec than the mode's is refused (-ENOTSUP): frames of one codec are
  not turned into another's. In FM
  (`CONFIG_FM_TX_MCU`, built in `recorder-fm-send`) a WAV recording goes
  through the audio loop to the HR_C6000 line input
  (`recorder_fmTxSamples()`, the loop without an input): the FM OpMode keys
  up while `recorder_sending()`, with the line input whatever `rec_fmTx`
  says, and the tone tail follows as after a PTT release. The read-ahead
  ring is allocated for each send: 64 codec frames, or 12 WAV frames
  (240 ms, up to 3840 bytes).- **Converted sends** (`recorder-stage2`): a WAV in M17, DMR and DMR2 is
  encoded while it is sent, a `.c2` or `.amb` in FM is decoded while it is
  sent. The codec thread of the mode does it, from memory to memory
  (`core/codec_pipe.h`, `codec_startPipe()`, `dmrCodec_startPipe()`): it
  reads the ring of the file and writes a second ring (16 frames, or 6
  blocks of samples) that `recorder_txPeek()` and `recorder_fmTxSamples()`
  take from. It starts at the first of these calls, when the OpMode
  transmits and has left its receive decoder; until the first frame is
  ready, some tens of ms, silence is sent. While a pipe runs the codec
  serves no audio path. The PTT, a mode change, `recorder_stop()` or
  1.5 s in which nobody takes a frame end it. The encoder takes the
  samples of the file as they are, without the microphone's gain. A 16 kHz
  file is decimated first.
  - A playback path is SOURCE_MCU to SINK_SPK at PRIO_PROMPT: while it plays,
    received audio of the same speaker is held back by the audio path rules.
  - **RX stops playback** (setting, on): a signal (`rtx_rxActivity()`) that
    starts during the playback ends it; one already there when the playback
    began (an FM squelch left open) does not. In DMR a new call always ends it, as the DMR OpMode
    restarts its decoder for each call.
  - Transmitting, or a mode change, always ends playback first.
  - An AMBE+2 file does not play in DMR2 mode: there the DMR codec holds the
    Codec2 vocoder (ENOTSUP).
- Not recorded: own FM TX without `rec_fmTx`, D-STAR, data and SMS
  frames.

## File format (version 1)
A header, then the frames back to back, all little-endian. The frame count is
the file size less the header, divided by the frame size; a cut last frame is
ignored. Nothing is rewritten after the start, so a file is valid at every
commit.

| Offset | Bytes | Field |
|---|---|---|
| 0 | 4 | magic `ORVR` |
| 4 | 1 | version, 1 |
| 5 | 1 | header size, 48 (a reader skips what it does not know) |
| 6 | 1 | format: 1 Codec2 3200, 2 AMBE+2 DMR voice frame, 3 PCM 16-bit, 4 µ-law, 5 IMA ADPCM |
| 7 | 1 | frame size in bytes: 8 (Codec2), 9 (AMBE+2), 320 (PCM), 160 (µ-law), 84 (IMA ADPCM block, 161 samples); 0 for PCM, as it does not fit (read the format) |
| 8 | 1 | frame length in ms, 20 |
| 9 | 1 | mode, `enum opmode` (FM 1, DMR 2, M17 3, DMR2 10), 0 for a memo |
| 10 | 1 | flags: bit 0 received, bit 1 own TX, bit 2 microphone memo, bit 3 manual, bit 4 received call to this radio alone |
| 11 | 1 | reserved, 0 |
| 12 | 6 | start, local time: year - 2000, month, day, hour, minute, second (all 0 without a clock) |
| 18 | 2 | reserved, 0 |
| 20 | 4 | RX frequency, Hz |
| 24 | 4 | DMR source ID (0 otherwise) |
| 28 | 4 | DMR destination ID (0 otherwise) |
| 32 | 10 | M17 source callsign, NUL padded |
| 42 | 6 | reserved, 0 |

**WAV files** (formats 3, 4 and 5; `docs/specs/audio-formats.md`) start
with a RIFF header: `RIFF`, size, `WAVE`, a `fmt ` chunk (PCM, µ-law or
IMA ADPCM, mono at 8 or 16 kHz), an optional `fact` chunk, an `orvr`
chunk of 48 bytes holding the header above, then the `data` chunk. ADPCM
blocks hold 161 samples; PCM and µ-law frames hold 160. For ADPCM, `fact`
gives the valid sample count, excluding padding. A reader that does not
know `orvr` skips it. The RIFF and `data` sizes and `fact` sample count
are written again at each commit, so a file cut by a power loss still plays
to its last commit.

Names: `/rec/YYYY-MM-DD_HHMM_<mode>.<ext>`, mode `fm`, `m17`, `dmr`,
`dmr2` or `mic`, extension `c2` (Codec2), `amb` (AMBE+2) or `wav`, as
`/rec/2026-12-23_1530_dmr.amb`. A name already taken gets `_2` to `_99`
before the extension. At most 31 bytes, under `LFS_NAME_MAX` (63).

On the PC, the frames of a `.c2` file after the header are a raw Codec2 3200
stream for `c2dec 3200`.

## Buffering and writing
The rtx thread never touches the file system. Its taps call
`recorder_frame()`, which only copies the frame into a RAM queue under a
short mutex and returns; a full queue drops the frame and counts it.

- The queue (`core/rec_queue.c`, `CONFIG_RECORDER_QUEUE` bytes, 2048 by
  default, on the heap from `recorder_init()`) holds records: a start record
  (the call: mode, flags, format, IDs, callsign) and frame records. A start
  record and its first frame go in together or not at all.
- The queue also decides where a file ends: a frame of another call, or
  after the hang time without a frame (`recQueue_expire()`), opens a new
  start. So the producer side and the writer agree on file boundaries.
- The recorder thread (`THREAD_PRIO_LOW`, `RECORDER_THREAD_STKSIZE`) pops
  records every 20 ms: a start record closes the file in progress and
  creates the next, frames are appended. The queue at 2048 bytes holds about
  4 s of Codec2 (11 bytes a frame with the record header) or 3.4 s of AMBE+2,
  enough to ride over a littlefs block erase and metadata compaction. While
  a WAV recording runs the queue is `CONFIG_RECORDER_WAV_QUEUE` bytes
  (16384: 0.5 s of PCM, 1 s of µ-law), allocated at its start and freed at
  its end.
- **WAV capture:** a capture thread (`THREAD_PRIO_RT`, only while a WAV
  recording runs) reads the input stream in 20 ms blocks, converts them
  and queues them with `recorder_frame()`'s path; it never touches the
  file system.
- **Pre-erase:** littlefs erases a block when it allocates it, inside
  `fs_write()` or `fs_close()`, and only in the recorder thread. The flash
  is never erased from the rtx thread, and the queue covers the erase time,
  which is what the pre-erase rule of flash-files.md asks for.
- **Commit:** littlefs keeps a file's new content invisible until close. The
  recorder closes and reopens the file (append) every commit period
  (setting: at the end only, 10 s, 30 s, 60 s; 30 s by default), so a power
  cut loses at most that much.
- **Low space:** before a file is created and every 5 s while writing, the
  free space (`fs_usage()`) is compared with the minimum (setting: 64 KB,
  256 KB, 1 MB, 4 MB; 256 KB by default). Below it the file is closed, the
  status shows the disk full, and no new file starts until space is free
  again (checked at the next start).
- No volume mounted: nothing is recorded (ENODEV to a start request).

## Vocoder sharing
`codec_*` and `dmrCodec_*` each run one codec thread for the whole firmware.
The OpModes own them in their modes (M17 the Codec2 codec, DMR, DMR2 and YSF
the DMR codec); the recorder borrows them:

- FM recording and microphone memos use the Codec2 codec, only in modes whose
  OpMode does not (not M17), with `codec_init()` and `codec_terminate()`
  around their use (reference counted).
- Playback uses the Codec2 codec, or the DMR codec: in DMR and YSF as the
  OpMode initialised it, in other modes (not DMR2) initialised by the
  recorder with `ambe_ops` and terminated after.
- `recorder_modeChange()` from `rtx.cpp`, after the old OpMode is disabled,
  and `recorder_releaseVocoders()` from the OpModes before they start a
  transmission, stop all of the recorder's vocoder use and wait for it (a
  codec thread join, tens of ms, at a mode change or a TX start only).
- The DMR OpMode pushes received frames to the decoder only while its own
  speaker path is open, so they never reach a playback.
- FM frames are taken only while the codec runs on the recorder's path
  (`codec_queueEmpty(path)`), so the frames of a voice prompt are never
  taken.

## Interfaces
- `core/rec_file.h`: header encode and parse, frame size per format, file
  name. Pure, no file system.
- `core/rec_queue.h`: the record queue. Pure, no locking (the recorder holds
  its mutex around each call).
- `core/recorder.h`: `recorder_init()`, `recorder_terminate()`,
  `recorder_frame()` (rtx thread), `recorder_modeChange()`,
  `recorder_releaseVocoders()`, `recorder_record()`, `recorder_stop()`,
  `recorder_play()`, `recorder_send()`, `recorder_getStatus()`,
  `recorder_changes()`.
- Send: `recorder_send(path)` opens the file and asks the rtx thread for
  TX (`sync_rtx`, never the radio API from the UI); the M17 and DMR
  OpModes call `recorder_txFrame(buf, len)` where they would read their
  encoder, and stop the TX when it returns -ENODATA (end of file).
- UI: top menu Recorder, a portable recorder screen: the state (stopped,
  recording, paused, playing), the file name, the time (mm:ss of the file
  written or played), a level bar (the input or output level), the free
  space as recording time left in the chosen format, and the source
  (Mic, Radio). Keys: Enter record or stop, `*` pause or resume, Up/Down
  previous or next recording, `#` play or stop, `0` source Mic or Radio,
  `5` send the selected recording in the current mode (asks first, as a
  TX), Esc back. The recordings are also played from Files.
  Built (`recorder-ui`): everything above but the level bar, which needs a
  level in `struct recorderStatus`. Settings > Recorder is drawn from the
  setting ids (`ui_settings_list.c`); FM TX rec is listed where
  `CONFIG_FM_TX_MCU` is set.
  Settings > Recorder: the settings below. Text is not in the string
  table, as the neighbouring scope and fox hunt screens.

## Settings (appended to `settings_t`, in the settings table)
| Field | Values | Default |
|---|---|---|
| `rec_auto` | auto record: 0 off, 1 RX, 2 TX, 3 both | 0 |
| `rec_fm`, `rec_m17`, `rec_dmr`, `rec_ysf` | modes auto recorded (DMR covers DMR2) | on |
| `rec_manualDir` | manual recording: 1 RX, 2 TX, 3 both | 3 |
| `rec_fmFormat` | FM RX and TX: 0 Codec2, 1 AMBE+2, 2 WAV PCM, 3 WAV µ-law | 0 |
| `rec_memoFormat` | microphone memos, the same choices | 2 |
| `rec_fmTx` | FM TX through the MCU, so it can be recorded | off |
| `rec_rxStopsPlay` | a signal ends playback | on |
| `rec_commit` | 0 at the end only, 1 10 s, 2 30 s, 3 60 s | 2 |
| `rec_hang` | 0 1 s, 1 2 s, 2 5 s, 3 10 s | 1 |
| `rec_minFree` | 0 64 KB, 1 256 KB, 2 1 MB, 3 4 MB | 1 |

## Host link (0x6A RECORDER, event 0x4D RECORDER)
Op byte first. ENOTSUP without `CONFIG_VOICE_RECORDER`.

| Op | Name | Payload | Response |
|---|---|---|---|
| 0x00 | STATUS | - | status (below) |
| 0x01 | RECORD | source u8: 0 radio, 1 microphone | -; ENODEV no volume, ENOSPC below the minimum, ENOTSUP (the source's vocoder not free in this mode), EBUSY transmitting (memo), playing or sending |
| 0x02 | STOP | - | -; ends a manual recording, a memo, a playback and a send |
| 0x03 | PLAY | path | -; ENOENT, EINVAL (not a recording), ENOTSUP (vocoder not free in this mode), EBUSY (recording manually, sending or transmitting) |
| 0x04 | PAUSE | - | -; pauses or resumes a recording or a playback, EINVAL if neither runs |
| 0x05 | SEND | path | -; ENOENT, EINVAL (not a recording), ENOTSUP (codec not the mode's), EPERM (TX locked), EBUSY (transmitting, recording manually or playing) |

The recordings are listed and fetched with the file commands (`/rec`).

The settings go through the settings table (`config set rec_auto=1`).

Status: state u8 (0 idle, 1 recording, 2 playing, 3 sending), flags u8 (bit 0 manual
radio recording, bit 1 memo, bit 2 auto record on, bit 3 disk full, bit 4 a
file open, bit 5 paused), frames u32 (of the file open or playing), dropped u32 (frames
dropped since boot), name length u8, name (the file open or playing).

Event 0x4D: the status, whenever the state, the flags or the file change;
sent whatever the event mask (a few per over).

`rtxctl.py rec status|start [--mic]|stop|pause|play NAME|send NAME|ls|get NAME
[LOCAL]`. A WAV recording plays on the PC as it is; a Codec2 one through
`c2dec` from codec2.

## Edge cases
- Flash full: the file closes, what was written stays.
- Power cut: the file keeps what was committed (commit period).
- The queue full (flash stalled longer than the queue): frames dropped and
  counted, the file stays valid.
- The volume unmounted (USB disk, `FS_UNMOUNT`): file operations fail, the
  file is dropped, recording stops.
- Date unknown (no RTC): the name uses 2000-00-00.

## Tests
- Catch2 `tests/unit/rec_file.cpp`: header round trip, bad magic, version,
  format, short header; names and collision suffixes; frame sizes.
- Catch2 `tests/unit/rec_queue.cpp`: start and frame records, a new start for
  another call or after the hang, wrap round, full queue drops and the start
  kept with its frame, manual sessions not split.
- Catch2 `tests/unit/recorder_send.cpp`: a WAV sent in M17 gives the bytes
  of a direct encoding, a `.c2` in FM its speech; sends cut short.
- `scripts/test_rtxctl.py`: the `rec` commands against the fake radio, the
  `.c2` to raw stream conversion and the WAV header.
- Radio: record and play an M17 and a DMR call; auto record of FM.

## Isolation
`CONFIG_VOICE_RECORDER` (needs `CONFIG_FLASH_FS`) in the target's
`hwconfig.h`: MD-UV3x0 and Linux. Modules `core/rec_file.c`,
`core/rec_queue.c`, `core/recorder.c`, `core/hostlink_recorder.c`,
`ui/default/ui_recorder.c`; taps in `OpMode_M17`, `OpMode_DMR`, `rtx.cpp`.

## Open
- D-STAR voice is not recorded; NXDN only by hand, not by auto record.
- Digital modes are not transcoded to WAV: their recordings stay `.c2` or
  `.amb`; set the FM and memo formats to WAV for files a PC plays.
