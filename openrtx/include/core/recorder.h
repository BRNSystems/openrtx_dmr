/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef RECORDER_H
#define RECORDER_H

#include "core/rec_file.h"
#include "core/rec_queue.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Voice recorder, docs/specs/voice-recorder.md: records received voice, own
 * transmissions and microphone memos as encoded frames into files of the
 * flash file system, and plays them back. Its thread does all the file and
 * vocoder work; the rtx thread only hands frames over with recorder_frame(),
 * and takes the frames of a recording sent over the air with
 * recorder_txPeek() and recorder_txDrop().
 */

/**
 * State of the recorder.
 */
enum recorderState {
    RECORDER_IDLE = 0,      ///< Neither recording nor playing.
    RECORDER_RECORDING = 1, ///< A recording session or a file open.
    RECORDER_PLAYING = 2,   ///< Playing a file.
    RECORDER_SENDING = 3,   ///< Sending a file over the air.
};

/**
 * Flags of the recorder status.
 */
enum recorderFlag {
    RECORDER_FLAG_MANUAL = 0x01,    ///< Manual recording of the radio.
    RECORDER_FLAG_MEMO = 0x02,      ///< Microphone memo.
    RECORDER_FLAG_AUTO = 0x04,      ///< Auto record on.
    RECORDER_FLAG_FULL = 0x08,      ///< Stopped below the space kept free.
    RECORDER_FLAG_FILE_OPEN = 0x10, ///< A file is being written.
    RECORDER_FLAG_PAUSED = 0x20,    ///< Recording or playback paused.
};

/**
 * What a manual recording takes.
 */
enum recorderSource {
    RECORDER_SOURCE_RADIO = 0, ///< What the current mode carries.
    RECORDER_SOURCE_MIC = 1,   ///< The microphone, a memo.
};

#define RECORDER_OVER_GAP_MS 1000 ///< Silence that ends a watched over.

/**
 * An over received and recorded, for recorder_takeOver().
 */
struct recorderOver {
    struct recCall call;      ///< Mode and source; its flags as recorded.
    uint32_t ms;              ///< Length of the voice.
    char path[REC_PATH_SIZE]; ///< The recording.
    bool temporary;           ///< No recording of the user: to be removed.
};

/**
 * Status of the recorder.
 */
struct recorderStatus {
    uint32_t frames;          ///< Frames of the file written or played.
    uint32_t dropped;         ///< Frames dropped since boot, queue full.
    char name[REC_NAME_SIZE]; ///< The file written or played, or "".
    uint8_t state;            ///< enum recorderState.
    uint8_t flags;            ///< enum recorderFlag.
};

/**
 * Allocate the queue and start the recorder thread. Called once at boot,
 * before the rtx thread starts.
 *
 * @return 0, or -ENOMEM.
 */
int recorder_init(void);

/**
 * Stop the recorder thread, close the file in progress and free the queue.
 * Called once at shutdown, after the rtx thread stops and before the file
 * system is unmounted.
 */
void recorder_terminate(void);

/**
 * Hand over a voice frame, from the rtx thread. Never blocks on the file
 * system: the frame is queued, or dropped if the queue is full. Recorded if a
 * manual recording runs, or by the auto record settings.
 *
 * @param call: the call, with REC_FLAG_RX or REC_FLAG_TX; its format gives
 * the frame size.
 * @param frame: the frame.
 */
void recorder_frame(const struct recCall *call, const uint8_t *frame);

/**
 * Hand over a block of the own FM transmission, sent through the MCU
 * (rec_fmTx), from the audio loop thread (core/audio_loop.h). It is
 * recorded as recorder_frame() records, in the FM format when that is a
 * WAV format, else as WAV mu-law: a vocoder cannot share the microphone
 * with the transmitter.
 *
 * @param samples: 8 kHz samples.
 * @param count: their number, REC_FRAME_SAMPLES.
 */
void recorder_fmTxBlock(const int16_t *samples, size_t count);

/**
 * Finish the FM transmit capture after its audio loop has stopped.
 */
void recorder_fmTxEnd(void);

/**
 * The rtx thread changes the operating mode: end the file in progress and
 * stop every use of a vocoder by the recorder, waiting for it, before the
 * new mode's OpMode takes the vocoders.
 *
 * @param opMode: the new mode, enum opmode.
 */
void recorder_modeChange(const uint8_t opMode);

/**
 * An OpMode is about to transmit: stop playback and memos, waiting for them,
 * so the codec threads are free.
 */
void recorder_releaseVocoders(void);

/**
 * Start a manual recording.
 *
 * @param source: enum recorderSource.
 * @return 0; -ENODEV without a file system, -ENOSPC below the space kept
 * free, -EBUSY while playing, recording the other source or transmitting
 * (memo), -ENOTSUP where the mode leaves no vocoder free (memo in M17).
 */
int recorder_record(const uint8_t source);

/**
 * Stop a manual recording, a memo and a playback.
 */
void recorder_stop(void);

/**
 * Play a recording to the speaker.
 *
 * @param path: absolute path of the file.
 * @return 0; -ENOENT, -EINVAL if not a recording, -ENOTSUP if its vocoder
 * is not free in this mode, -EBUSY while recording manually or transmitting,
 * -ENODEV without a file system.
 */
int recorder_play(const char *path);

/**
 * Get the status.
 *
 * @param st: the status.
 */
void recorder_getStatus(struct recorderStatus *st);

/**
 * Count of status changes, to send an event when it moves.
 *
 * @return the count, wrapping.
 */
uint32_t recorder_changes(void);

/**
 * Pause or resume the manual recording, the memo or the playback. A paused
 * recording keeps its file open and takes no frames.
 *
 * @return 0, or -EINVAL if nothing of these runs.
 */
int recorder_pause(void);

/**
 * Send a recording over the air: a Codec2 file in M17 and DMR2 and an
 * AMBE+2 file in DMR as they are, a WAV file in any of them, encoded on the
 * way, and every file in FM where CONFIG_FM_TX_MCU is set.
 * The OpMode transmits while recorder_sending(), taking the frames with
 * recorder_txPeek() and recorder_txDrop(), or in FM the samples with
 * recorder_fmTxSamples(). The send
 * ends at the end of the file, at recorder_stop(), when the PTT is pressed,
 * on a mode change, or when no frame is taken for a while.
 *
 * @param path: the recording.
 * @return 0, -ENODEV, -ENOENT, -EINVAL (not a recording), -ENOTSUP (not
 * the codec of the mode, or a mode that does not send files), -EPERM (TX
 * locked), -EBUSY (transmitting, recording manually or playing).
 */
int recorder_send(const char *path);

/**
 * @return true while a recording is sent: the OpModes transmit it in
 * place of the microphone. Any thread.
 */
bool recorder_sending(void);

/**
 * The next frame of the recording sent, left in place. rtx thread.
 *
 * @param frame: the frame.
 * @param len: bytes of a frame of the mode: 8 Codec2, 9 AMBE+2.
 * @return 0, -EAGAIN if the file is not read that far yet, -ENODATA at its
 * end or when no send runs.
 */
int recorder_txPeek(uint8_t *frame, const size_t len);

/**
 * The next 20 ms of a WAV recording sent in FM (CONFIG_FM_TX_MCU), from
 * the audio loop thread (core/audio_loop.h, audioLoopSource): silence
 * while the file is read ahead.
 *
 * @param samples: filled with 8 kHz samples.
 * @param count: their number, REC_FRAME_SAMPLES.
 * @return false when the send is over.
 */
bool recorder_fmTxSamples(int16_t *samples, size_t count);

/**
 * Format a recording of a raw source takes now: the source's format
 * setting, a WAV in the encoding of the WAV format setting.
 *
 * @param mic: true for a microphone memo, false for FM received audio.
 * @return the enum recFormat.
 */
uint8_t recorder_rawFormat(const bool mic);

/**
 * Record every over received, one file for each, also with auto record off,
 * for a relay (core/parrot.h). An over ends after RECORDER_OVER_GAP_MS
 * without voice.
 *
 * @param longest: an over is cut after this many ms; 0 to stop.
 */
void recorder_watchOvers(const uint32_t longest);

/**
 * Take the last over recorded. A temporary one is written over by the next,
 * unless recorder_holdOver() is called.
 *
 * @param over: filled with it.
 * @return true if there was one since the last call.
 */
bool recorder_takeOver(struct recorderOver *over);

/**
 * Keep the file of the over just taken: the next temporary one goes to the
 * other of the two files, over the one held before.
 */
void recorder_holdOver(void);

/**
 * Send a text as Morse tones in FM, as a recording is sent: 700 Hz, 20 words
 * per minute. Only with CONFIG_FM_TX_MCU.
 *
 * @param text: letters and digits.
 * @return 0, -ENODEV, -ENOTSUP in another mode, -EPERM (TX locked), -EBUSY as
 * recorder_send(), -EINVAL for a text without Morse, -ENOMEM.
 */
int recorder_sendMorse(const char *text);

/**
 * Drop the frame recorder_txPeek() gave, once transmitted. rtx thread.
 */
void recorder_txDrop(void);

/**
 * @param index: settings_t rec_commit.
 * @return the commit period, ms; 0 at the end of the file only.
 */
uint32_t recorder_commitMs(const uint8_t index);

/**
 * @param index: settings_t rec_hang.
 * @return the longest gap within an over, ms.
 */
uint32_t recorder_hangMs(const uint8_t index);

/**
 * @param index: settings_t rec_minFree.
 * @return the space kept free, bytes.
 */
uint32_t recorder_minFree(const uint8_t index);

#ifdef __cplusplus
}
#endif

#endif // RECORDER_H
