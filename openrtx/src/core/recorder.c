/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/recorder.h"
#include "core/audio_codec.h"
#include "core/codec_pipe.h"
#include "core/audio_loop.h"
#include "core/audio_path.h"
#include "core/datetime.h"
#include "core/audio_stream.h"
#include "core/fs.h"
#include "core/ima_adpcm.h"
#include "core/memory_profiling.h"
#include "core/rec_capture.h"
#include "core/audio_rate.h"
#include "core/settings.h"
#include "core/state.h"
#include "core/threads.h"
#include "core/hostlink.h"
#include "core/utils.h"
#include "interfaces/delays.h"
#include "interfaces/platform.h"
#include "protocols/data/cw.h"
#include "rtx/rtx.h"
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/trace.h"
#ifdef CONFIG_DMR
#include "core/ambe.h"
#include "core/dmr_codec.h"
#endif

#ifndef CONFIG_RECORDER_QUEUE
#define CONFIG_RECORDER_QUEUE 4096
#endif

#define BUSY_PERIOD_MS 20   ///< Thread period while working.
#define IDLE_PERIOD_MS 100  ///< Thread period with nothing to do.
#define SPACE_CHECK_MS 5000 ///< Free space check while writing.
#define START_RETRY_MS 500  ///< Encoder start retry.
#define PLAY_CHUNK_FRAMES 8 ///< Frames read from a file at a time.
#define DMR_QUEUE_AHEAD 3   ///< DMR codec frames queued ahead.
#define C2_HALF_BYTES 8     ///< Codec2 3200 frame, 20 ms.
#define SEND_RING_FRAMES 64 ///< Codec frames of a file read ahead to send.
#define SEND_WAV_FRAMES 12  ///< WAV frames read ahead, 240 ms, FM.
#define SEND_FRAME_MAX 9    ///< Largest codec frame sent: AMBE+2.
#define SEND_OUT_FRAMES 16  ///< Encoded frames converted ahead, 320 ms.
#define SEND_OUT_BLOCKS 6   ///< Decoded blocks converted ahead, 120 ms.
#define SEND_PIPE_AHEAD 4   ///< File frames 20 ms of any WAV needs, at most.
#define SEND_STALL_MS 1500  ///< A send no OpMode takes from is stopped.
#define PLAY_STAGE_BLOCKS 2 ///< ADPCM blocks a 20 ms stream block needs.
#define PLAY_DRAIN_BLOCKS 3 ///< Silence blocks to drain double-buffered output.

#define OVER_SLOTS 2       ///< Temporary files of the overs watched.
#define MORSE_WPM 20
#define MORSE_PULSES 160   ///< Elements of a callsign, twelve per character.
#define MORSE_LEVEL 8000.0f
#define MORSE_COS 0.852640164f ///< Of 2 pi 700 Hz / 8000 Hz.
#define MORSE_SIN 0.522498565f
#define US_PER_SAMPLE 125U ///< At 8 kHz.

/**
 * The vocoder a playback or an encoder uses.
 */
enum vocoder {
    VOC_NONE = 0,   ///< None.
    VOC_CODEC2 = 1, ///< core/audio_codec.h.
    VOC_DMR = 2,    ///< core/dmr_codec.h, with ambe_ops.
    VOC_WAV = 3,    ///< No vocoder: WAV samples (rec_capture, a stream).
};

/**
 * What the encoder of the recorder thread records.
 */
enum encoderKind {
    ENC_FM = 0,  ///< FM received audio.
    ENC_MIC = 1, ///< Microphone memo.
};

/**
 * A playback in progress: recorder thread only.
 */
struct playback {
    struct fsFile *file;                            ///< Being played.
    struct recHeader hdr;                           ///< Its header.
    uint8_t buf[PLAY_CHUNK_FRAMES * REC_FRAME_MAX]; ///< Frames read.
    stream_sample_t wav[REC_FRAME_SAMPLES * 4];     ///< WAV output.
    int16_t wide[REC_FRAME_SAMPLES * 2];            ///< Block to decimate.
    struct audioDecimator *dec;                     ///< Or NULL.
    struct imaAdpcm adpcm;                          ///< ADPCM decoder.
    uint8_t stage[PLAY_STAGE_BLOCKS][IMA_ADPCM_BLOCK_BYTES]; ///< Its blocks.
    size_t bufFrames;                               ///< Frames in buf.
    size_t bufNext;                                 ///< Next frame of buf.
    uint32_t samplesLeft;                           ///< ADPCM samples left.
    streamId stream;                                ///< WAV output.
    uint8_t blockFrames;                            ///< Frames of a block.
    uint8_t drainBlocks;                            ///< Silence after EOF.
    pathId path;                                    ///< Speaker path.
    uint8_t vocoder;                                ///< enum vocoder.
    bool ownDmrInit;                                ///< DMR codec ours.
    bool eof;                                       ///< All frames read.
    bool rxBusy;                                    ///< RX heard, not new.
};

/**
 * A recording sent over the air. The recorder thread reads the file ahead
 * into the ring, the rtx thread takes the frames: ring under mutex.
 */
struct send {
    struct fsFile *file; ///< Being sent.
    long long lastTake;  ///< Frame last taken, ms.
    uint8_t *ring;       ///< Frames read ahead, on the heap while sending.
    struct audioDecimator *dec; ///< 16 kHz file to 8 kHz, or NULL.
    struct imaAdpcm adpcm;      ///< ADPCM decoder, audio loop thread.
    uint32_t samplesLeft;       ///< ADPCM samples left.
    uint8_t frame[REC_FRAME_MAX]; ///< File frame scratch.
    int16_t wide[REC_FRAME_SAMPLES]; ///< Wideband sample scratch.
    bool adpcmLoaded;           ///< Current block remains in the ring.
    uint16_t frameSize;  ///< Bytes of a frame.
    uint16_t rate;       ///< Sample rate of the file, Hz.
    uint8_t slots;       ///< Frames the ring holds.
    uint8_t head;        ///< Next frame taken.
    uint8_t count;       ///< Frames in the ring.
    uint8_t format;      ///< enum recFormat of the file.
    bool eof;            ///< All frames read.
};

/**
 * A send whose file is not what the mode transmits: a codec converts it
 * (core/codec_pipe.h), a WAV to the frames of a digital mode, or frames to
 * samples for FM. The codec thread reads the ring of struct send and writes
 * this one, which the rtx or the audio loop thread takes. Under mutex.
 */
struct sendPipe {
    uint8_t *ring;   ///< Converted, on the heap while sending, or NULL.
    size_t unitSize; ///< Bytes of a frame or block of samples.
    uint8_t slots;   ///< What the ring holds.
    uint8_t head;    ///< Next one taken.
    uint8_t count;   ///< In the ring.
    uint8_t vocoder; ///< enum vocoder started, VOC_NONE before.
    bool ownDmrInit; ///< The DMR codec is ours.
    bool wanted;     ///< The OpMode transmits: the codec may start.
    bool eof;        ///< Everything converted.
};

struct adpcmCapture {
    struct imaAdpcm encoder;
    struct recCall call;
    uint32_t hang;
    bool active;
};

/**
 * Overs recorded for a relay, recorder_watchOvers(). Under mutex.
 */
struct overWatch {
    struct recorderOver done; ///< The last one, for recorder_takeOver().
    struct recCall call;      ///< Being received.
    long long start;          ///< Its first frame, ms.
    long long last;           ///< Its last frame so far.
    uint32_t longest;         ///< Cut after this, ms; 0: no watch.
    uint8_t slot;             ///< Of the temporary files.
    bool clean;               ///< The temporary files are to be removed.
    bool ready;               ///< done is new.
    bool temporary;           ///< The file being written is.
};

/**
 * Morse text sent in FM, recorder_sendMorse().
 */
struct morseSend {
    size_t count;    ///< Elements.
    size_t next;     ///< The one sent now.
    uint32_t left;   ///< Samples left of it.
    float cosine;    ///< Tone oscillator, a rotating vector.
    float sine;
    struct ook_pulse pulse[]; ///< The elements.
};

/**
 * The recorder. One allocation, the queue ring at the end.
 */
struct recorder {
    pthread_t thread;             ///< The recorder thread.
    pthread_mutex_t mutex;        ///< Queue, requests and status.
    pthread_mutex_t vocMutex;     ///< Use of the vocoders.
    struct fsFile *file;          ///< File being written.
    struct playback play;         ///< Playback.
    struct send send;             ///< Sending, send.file not NULL.
    struct sendPipe pipe;         ///< Its conversion, pipe.ring not NULL.
#ifdef CONFIG_PARROT
    struct overWatch overs;       ///< Overs for a relay, under mutex.
    struct morseSend *morse;      ///< Text sent, under mutex, or NULL.
#endif
    struct recQueue queue;        ///< Frames to write.
    struct recorderStatus status; ///< Status, under mutex.
    struct recHeader hdr;         ///< Header of the file written.
    struct recCall encCall;       ///< Call of the encoder's frames.
    struct adpcmCapture rxAdpcm;  ///< RX or memo encoder, under mutex.
    struct adpcmCapture txAdpcm;  ///< FM TX encoder, under mutex.
    long long lastCommit;         ///< File last committed, ms.
    uint32_t frameAcc;            ///< Fractional status frame numerator.
    long long lastSpaceCheck;     ///< Free space last checked, ms.
    long long encRetryAt;         ///< Encoder start retry time, ms.
    long long sqlClosedAt;        ///< FM squelch closed since, ms.
    uint32_t changes;             ///< Status changes, under mutex.
    uint32_t dataBytes;           ///< Frame bytes of the file written.
    pathId encPath;               ///< Encoder input path.
    char path[REC_PATH_SIZE];     ///< File being written.
    char playReq[REC_PATH_SIZE];  ///< Playback requested, "" none.
    char sendReq[REC_PATH_SIZE];  ///< Send requested, "" none.
    uint8_t opMode;               ///< Current mode, enum opmode.
    uint8_t encKind;              ///< enum encoderKind.
    uint8_t encVoc;               ///< enum vocoder of the encoder.
    bool encRunning;              ///< Encoder started.
    bool encOwnDmr;               ///< The encoder initialised the DMR codec.
    bool manual;                  ///< Manual recording of the radio.
    bool memo;                    ///< Microphone memo.
    bool paused;                  ///< Recording or playback paused.
    bool sending;                 ///< A send runs: the OpModes transmit.
    bool stopPlay;                ///< Playback stop requested.
    bool full;                    ///< Below the space kept free.
    bool quit;                    ///< recorder_terminate() called.
};

static struct recorder *rec;

/*
 * The frame queue, static: it lives as long as the recorder, which starts
 * at boot, and on STM32F4 .bss is the core-coupled RAM, which only the CPU
 * reads, leaving the heap to Codec2. The rest of struct recorder stays on
 * the heap: its playback buffer is read by the audio DMA.
 */
static uint8_t queueRing[CONFIG_RECORDER_QUEUE];
#ifdef _MIOSIX
THREAD_MEMORY(threadMemory, RECORDER_THREAD_STKSIZE);
#endif

static const uint16_t commitS[REC_COMMITS] = { 0, 10, 30, 60 };
static const uint16_t hangMs[REC_HANGS] = { 1000, 2000, 5000, 10000 };
static const uint16_t minFreeKb[REC_MIN_FREES] = { 64, 256, 1024, 4096 };

static void finishAdpcm(struct adpcmCapture *capture);
#ifdef CONFIG_PARROT
static bool autoRecords(const struct recCall *call);
static bool modeSends(const uint8_t opMode);
#endif
static bool sendOver(const struct send *sd);
static void startPipe(struct send *sd);
static void stopPipe(void);

uint32_t recorder_commitMs(const uint8_t index)
{
    return commitS[index % REC_COMMITS] * 1000U;
}

uint32_t recorder_hangMs(const uint8_t index)
{
    return hangMs[index % REC_HANGS];
}

uint32_t recorder_minFree(const uint8_t index)
{
    return minFreeKb[index % REC_MIN_FREES] * 1024U;
}

/*
 * The longest gap within an over, of the setting or of a relay.
 */
static uint32_t hangNow(void)
{
#ifdef CONFIG_PARROT
    if (rec->overs.longest != 0)
        return RECORDER_OVER_GAP_MS;
#endif
    return recorder_hangMs(state.settings.recHang);
}

/*
 * Count samples in the status, whose frames are 20 ms at 8 kHz. Under mutex.
 */
static void countSamples(const uint16_t rate, const size_t samples)
{
    const uint32_t hz = (rate != 0) ? rate : REC_RATE_8K;
    const uint32_t frame = hz * REC_FRAME_SAMPLES;

    rec->frameAcc += samples * REC_RATE_8K;
    while (rec->frameAcc >= frame) {
        rec->frameAcc -= frame;
        rec->status.frames++;
    }
}

static void countFrame(const uint16_t rate)
{
    countSamples(rate, REC_FRAME_SAMPLES);
}

/*
 * Status, under mutex.
 */
static void changed(void)
{
    rec->changes++;
}

static void setStatus(const uint8_t state, const char *name,
                      const uint32_t frames)
{
    trace_event("rec st%u %.18s", state, name);
    pthread_mutex_lock(&rec->mutex);
    rec->status.state = state;
    rec->status.frames = frames;
    rec->frameAcc = 0;
    snprintf(rec->status.name, sizeof(rec->status.name), "%s", name);
    changed();
    pthread_mutex_unlock(&rec->mutex);
}

static const char *baseName(const char *path)
{
    const char *slash = strrchr(path, '/');
    return (slash == NULL) ? path : slash + 1;
}

/*
 * Free space against the setting. Any thread but the rtx one.
 */
static bool spaceLeft(void)
{
    struct fsUsage usage;

    if (fs_usage(&usage) < 0)
        return false;

    const uint64_t freeBytes = (uint64_t)(usage.blockCount - usage.blocksUsed)
                             * usage.blockSize;
    return freeBytes >= recorder_minFree(state.settings.recMinFree);
}

static void setFull(const bool full)
{
    if (rec->full == full)
        return;

    rec->full = full;
    pthread_mutex_lock(&rec->mutex);
    changed();
    pthread_mutex_unlock(&rec->mutex);
}

/*
 * Writing files: recorder thread only.
 */
static void fillHeader(struct recHeader *hdr, const struct recCall *call)
{
    const datetime_t t = utcToLocalTime(state.time,
                                        state.settings.utc_timezone);

    memset(hdr, 0, sizeof(*hdr));
    hdr->frequency = state.channel.rx_frequency;
    hdr->srcId = call->srcId;
    hdr->dstId = call->dstId;
    memcpy(hdr->callsign, call->callsign, REC_CALLSIGN_SIZE);
    hdr->format = call->format;
    hdr->rate = call->rate;
    hdr->mode = call->mode;
    hdr->flags = call->flags;
    hdr->start.year = t.year;
    hdr->start.month = (uint8_t)t.month;
    hdr->start.day = (uint8_t)t.date;
    hdr->start.hour = (uint8_t)t.hour;
    hdr->start.minute = (uint8_t)t.minute;
    hdr->start.second = (uint8_t)t.second;
}

/*
 * Create a file of a name not taken yet, in rec->path.
 */
static int createFile(const struct recHeader *hdr)
{
    const uint8_t flags = FS_O_WRITE | FS_O_CREATE | FS_O_EXCL;
    char name[REC_NAME_SIZE];
    int ret = fs_mkdir(REC_DIR);

    if ((ret < 0) && (ret != -EEXIST))
        return ret;

    for (uint8_t suffix = 1; suffix <= REC_NAME_SUFFIX_MAX; suffix++) {
        recFile_name(hdr, suffix, name);
        snprintf(rec->path, sizeof(rec->path), "%s/%s", REC_DIR, name);
        ret = fs_open(&rec->file, rec->path, flags);
        if (ret != -EEXIST)
            return ret;
    }

    return -EEXIST;
}

/*
 * The file is no longer written: closed, or lost after an error.
 */
static void fileClosed(void)
{
    trace_event("rec file closed");
    rec->file = NULL;

    pthread_mutex_lock(&rec->mutex);
    rec->status.flags &= ~RECORDER_FLAG_FILE_OPEN;
    if (rec->status.state == RECORDER_RECORDING)
        rec->status.state = RECORDER_IDLE;
    changed();
    pthread_mutex_unlock(&rec->mutex);
}

/*
 * A WAV file carries its sizes in its header: write them for the frames
 * written so far. The position is left at the end of the file.
 */
static int patchWavSizes(void)
{
    uint8_t riff[4];
    uint8_t data[4];
    uint8_t fact[4];
    int ret = 0;

    if (!recFile_isWav(rec->hdr.format))
        return 0;

    rec->hdr.dataBytes = rec->dataBytes;
    recFile_wavSizes(&rec->hdr, riff, data);

    ret = fs_seek(rec->file, REC_WAV_RIFF_OFS);
    if (ret == 0)
        ret = (fs_write(rec->file, riff, sizeof(riff)) == sizeof(riff)) ? 0 :
                                                                          -EIO;
    if (ret == 0)
        ret = fs_seek(rec->file, rec->hdr.headerSize - sizeof(data));
    if (ret == 0)
        ret = (fs_write(rec->file, data, sizeof(data)) == sizeof(data)) ? 0 :
                                                                          -EIO;
    if ((ret == 0) && recFile_wavFact(&rec->hdr, fact)) {
        ret = fs_seek(rec->file, REC_WAV_FACT_OFS);
        if (ret == 0)
            ret = (fs_write(rec->file, fact, sizeof(fact)) == sizeof(fact)) ?
                      0 :
                      -EIO;
    }
    if (ret == 0)
        ret = fs_seek(rec->file, rec->hdr.headerSize + rec->dataBytes);

    return ret;
}

#ifdef CONFIG_PARROT
static uint32_t recordedMs(void)
{
    const struct recHeader *hdr = &rec->hdr;
    const uint32_t rate = (hdr->rate != 0) ? hdr->rate : REC_RATE_8K;
    const uint32_t samples =
        (hdr->format == REC_FORMAT_ADPCM) ?
            hdr->samples :
            (rec->dataBytes / recFile_frameSize(hdr->format)
             * REC_FRAME_SAMPLES);

    return samples / (rate / 1000U);
}

/*
 * A file was closed: offer it to the relay, if there is one.
 */
static void overEnded(void)
{
    struct overWatch *ow = &rec->overs;
    const uint8_t wanted = REC_FLAG_RX;
    const uint8_t mask = REC_FLAG_RX | REC_FLAG_TX | REC_FLAG_MIC
                       | REC_FLAG_MANUAL;

    pthread_mutex_lock(&rec->mutex);
    if ((ow->longest != 0) && ((rec->hdr.flags & mask) == wanted)) {
        struct recorderOver *over = &ow->done;
        over->call.srcId = rec->hdr.srcId;
        over->call.dstId = rec->hdr.dstId;
        memcpy(over->call.callsign, rec->hdr.callsign, REC_CALLSIGN_SIZE);
        over->call.mode = rec->hdr.mode;
        over->call.flags = rec->hdr.flags;
        over->call.format = rec->hdr.format;
        over->call.rate = rec->hdr.rate;
        over->ms = recordedMs();
        over->temporary = ow->temporary;
        snprintf(over->path, sizeof(over->path), "%s", rec->path);
        ow->ready = true;
    }
    pthread_mutex_unlock(&rec->mutex);
}

static void temporaryPath(char *path, const size_t size, const uint8_t slot)
{
    snprintf(path, size, REC_DIR "/parrot%u.tmp", slot + 1U);
}

/*
 * Remove the temporary files once nobody wants them: at boot, where a power
 * cut may have left them, and after the watch.
 */
static void cleanOvers(void)
{
    struct overWatch *ow = &rec->overs;
    char path[REC_PATH_SIZE];

    if (!ow->clean || (ow->longest != 0) || (rec->file != NULL)
        || (rec->send.file != NULL) || rtx_isTransmitting())
        return;

    ow->clean = false;
    for (uint8_t slot = 0; slot < OVER_SLOTS; slot++) {
        temporaryPath(path, sizeof(path), slot);
        fs_remove(path);
    }
}
#endif

/*
 * Remove a recording of 0 bytes: the power was cut before its first commit.
 */
static bool removeEmpty(void)
{
    char path[REC_PATH_SIZE] = "";
    struct fsInfo info;
    struct fsDir *dir;

    if (fs_dirOpen(&dir, REC_DIR) < 0)
        return false;

    while ((path[0] == '\0') && (fs_dirRead(dir, &info) == 1)) {
        if ((info.type == FS_TYPE_FILE) && (info.size == 0)
            && (strlen(info.name) < (sizeof(path) - sizeof(REC_DIR))))
            snprintf(path, sizeof(path), REC_DIR "/%.*s",
                     (int)(sizeof(path) - sizeof(REC_DIR) - 1), info.name);
    }
    fs_dirClose(dir);

    return (path[0] != '\0') && (fs_remove(path) == 0);
}

static void closeFile(void)
{
    if (rec->file == NULL)
        return;

    patchWavSizes();
    fs_close(rec->file);
    fileClosed();
#ifdef CONFIG_PARROT
    overEnded();
#endif
}

#ifdef CONFIG_PARROT
/*
 * A file begins: the over offered before may be written over from here on.
 * Returns true for one only the relay wants.
 */
static bool beginOver(const struct recCall *call)
{
    struct overWatch *ow = &rec->overs;
    const bool ofUser = ((call->flags & REC_FLAG_MANUAL) != 0)
                     || ((call->flags & REC_FLAG_MIC) != 0)
                     || autoRecords(call);

    pthread_mutex_lock(&rec->mutex);
    ow->ready = false;
    ow->temporary = !ofUser;
    pthread_mutex_unlock(&rec->mutex);

    return !ofUser;
}

static int createTemporary(void)
{
    const int ret = fs_mkdir(REC_DIR);

    if ((ret < 0) && (ret != -EEXIST))
        return ret;

    temporaryPath(rec->path, sizeof(rec->path), rec->overs.slot);
    return fs_open(&rec->file, rec->path,
                   FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC);
}
#endif

static void openFile(const struct recCall *call, const long long now)
{
    struct recHeader *hdr = &rec->hdr;
    uint8_t buf[REC_HEADER_MAX];

    closeFile();

    if (!fs_isMounted())
        return;

    if (!spaceLeft()) {
        setFull(true);
        return;
    }

    setFull(false);
    fillHeader(hdr, call);
#ifdef CONFIG_PARROT
    const int ret = beginOver(call) ? createTemporary() : createFile(hdr);
#else
    const int ret = createFile(hdr);
#endif
    if (ret < 0) {
        rec->file = NULL;
        return;
    }

    const size_t len = recFile_writeHeader(hdr, buf);
    hdr->headerSize = (uint16_t)len;
    rec->dataBytes = 0;
    if (fs_write(rec->file, buf, len) != (int)len) {
        fs_close(rec->file);
        fs_remove(rec->path);
        rec->file = NULL;
        return;
    }

    rec->lastCommit = now;
    rec->lastSpaceCheck = now;

    pthread_mutex_lock(&rec->mutex);
    rec->status.flags |= RECORDER_FLAG_FILE_OPEN;
    pthread_mutex_unlock(&rec->mutex);
    setStatus(RECORDER_RECORDING, baseName(rec->path), 0);
}

/*
 * End the session: a manual recording or memo stops, the next frame of an
 * auto recording starts a new file.
 */
static void endSession(void)
{
    trace_event("rec session end");
    pthread_mutex_lock(&rec->mutex);
    finishAdpcm(&rec->rxAdpcm);
    finishAdpcm(&rec->txAdpcm);
    recQueue_end(&rec->queue);
    rec->manual = false;
    rec->memo = false;
    rec->status.flags &= ~(RECORDER_FLAG_MANUAL | RECORDER_FLAG_MEMO);
    changed();
    pthread_mutex_unlock(&rec->mutex);
}

/*
 * A write failed, the volume full or gone: keep what was written and stop.
 */
static void writeFailed(void)
{
    closeFile();
    endSession();
    setFull(fs_isMounted() && !spaceLeft());
}

static void writeFrame(const struct recRecord *r)
{
    if (rec->file == NULL)
        return;

    if (fs_write(rec->file, r->frame, r->len) != r->len) {
        trace_event("rec write failed");
        writeFailed();
        return;
    }

    rec->dataBytes += r->len;
    if (r->kind == REC_RECORD_ADPCM)
        rec->hdr.samples += r->samples;
    pthread_mutex_lock(&rec->mutex);
    countSamples(rec->hdr.rate, r->kind == REC_RECORD_ADPCM ? r->samples :
                                                              REC_FRAME_SAMPLES);
    pthread_mutex_unlock(&rec->mutex);
}

/*
 * littlefs shows what was written once the file is closed: close and reopen
 * it every commit period, and check the space left.
 */
static void maintainFile(const long long now)
{
    if (rec->file == NULL)
        return;

    // Reopened without FS_O_APPEND, so the WAV sizes can be patched
    const uint32_t commit = recorder_commitMs(state.settings.recCommit);
    if ((commit != 0) && ((now - rec->lastCommit) >= (long long)commit)) {
        rec->lastCommit = now;
        patchWavSizes();
        fs_close(rec->file);
        rec->file = NULL;
        int ret = fs_open(&rec->file, rec->path, FS_O_WRITE);
        if (ret == 0)
            ret = fs_seek(rec->file, rec->hdr.headerSize + rec->dataBytes);
        if (ret < 0) {
            if (rec->file != NULL)
                fs_close(rec->file);
            fileClosed();
            endSession();
            return;
        }
    }

    if ((now - rec->lastSpaceCheck) < SPACE_CHECK_MS)
        return;

    rec->lastSpaceCheck = now;
    if (!spaceLeft()) {
        closeFile();
        setFull(true);
        endSession();
    }
}

static void drainQueue(const long long now)
{
    const uint32_t hang = hangNow();
    struct recRecord r;

    pthread_mutex_lock(&rec->mutex);
    bool manual = rec->manual || rec->memo;
    const bool pending = rec->rxAdpcm.active
                         && !imaAdpcm_blockEnd(&rec->rxAdpcm.encoder);
    if (!pending)
        recQueue_expire(&rec->queue, now, manual ? 0 : hang);
    pthread_mutex_unlock(&rec->mutex);

    for (;;) {
        pthread_mutex_lock(&rec->mutex);
        bool got = recQueue_pop(&rec->queue, &r);
        bool open = rec->queue.open;
        pthread_mutex_unlock(&rec->mutex);

        if (!got) {
            if (!open)
                closeFile();
            return;
        }

        if (r.kind == REC_RECORD_START)
            openFile(&r.call, now);
        else
            writeFrame(&r);
    }
}

/*
 * Producing frames.
 */
/*
 * A direction setting (enum recDir: bit 0 RX, bit 1 TX) takes the frame:
 * REC_FLAG_RX and REC_FLAG_TX are the same bits.
 */
static bool directionTakes(const uint8_t dir, const struct recCall *call)
{
    return (dir & call->flags & (REC_FLAG_RX | REC_FLAG_TX)) != 0;
}

static bool autoRecords(const struct recCall *call)
{
    const settings_t *s = &state.settings;

    if ((call->flags & REC_FLAG_OWN) && (s->recMissed == MISSED_RECORD))
        return true;

    if (!directionTakes(s->recAuto, call))
        return false;

    switch (call->mode) {
        case OPMODE_FM:
            return s->recFm;
        case OPMODE_M17:
            return s->recM17;
        case OPMODE_DMR:
        case OPMODE_DMR2:
            return s->recDmr;
        case OPMODE_YSF:
            return s->recYsf;
        default:
            return false;
    }
}

#ifdef CONFIG_PARROT
/*
 * Whether a relay wants the frame: received, in a mode it can send in, and the
 * over not too long. Under mutex.
 */
static bool overWanted(const struct recCall *call)
{
    struct overWatch *ow = &rec->overs;
    const long long now = getTick();

    if ((ow->longest == 0) || ((call->flags & REC_FLAG_RX) == 0)
        || !modeSends(call->mode))
        return false;

    if (((now - ow->last) > RECORDER_OVER_GAP_MS)
        || !recQueue_sameCall(call, &ow->call)) {
        ow->call = *call;
        ow->start = now;
    }
    ow->last = now;

    return (now - ow->start) < (long long)ow->longest;
}
#endif

/*
 * Queue a frame of the radio or of the encoder, under mutex.
 */
static bool prepareCall(const struct recCall *call, struct recCall *c,
                        uint32_t *hang)
{
    *c = *call;
    *hang = 0;

    bool take = false;
    if (rec->memo)
        take = (call->flags & REC_FLAG_MIC) != 0;
    else if (rec->manual)
        take = directionTakes(state.settings.recManualDir, call);
    else
        take = autoRecords(call);

    // A paused recording keeps its file open and takes nothing
    if ((rec->manual || rec->memo) && rec->paused)
        take = false;

    if (rec->manual || rec->memo)
        c->flags |= REC_FLAG_MANUAL;
    else
        *hang = hangNow();

#ifdef CONFIG_PARROT
    // Asked in any case: it follows the over
    const bool relayed = overWanted(call);
    if (!rec->manual && !rec->memo)
        take = take || relayed;
#endif

    return take;
}

static void queueFrame(const struct recCall *call, const uint8_t *frame)
{
    struct recCall c;
    uint32_t hang;

    pthread_mutex_lock(&rec->mutex);
    if (prepareCall(call, &c, &hang)) {
        recQueue_frame(&rec->queue, &c, frame, getTick(), hang);
        rec->status.dropped = rec->queue.dropped;
    }

    pthread_mutex_unlock(&rec->mutex);
}

void recorder_frame(const struct recCall *call, const uint8_t *frame)
{
    if (rec == NULL)
        return;

    // A memo takes the microphone alone
    if (call->flags & REC_FLAG_MIC)
        return;

    queueFrame(call, frame);
}

/*
 * The radio transmits or is about to: the OpModes take the vocoders.
 * Checked under vocMutex before the recorder starts one, so a TX start that
 * releases the vocoders (recorder_releaseVocoders()) comes either before the
 * check or after the start, and stops it.
 */
static bool txWanted(void)
{
    return rtx_isTransmitting() || platform_getPttStatus() || hostlink_ptt();
}

/*
 * The encoder of the raw sources, FM RX audio or the microphone, in the
 * format of the source's setting: Codec2 (codec_*), AMBE+2 (dmrCodec_*
 * with ambe_ops) or WAV (rec_capture). Started and stopped under vocMutex.
 */
static uint8_t wavFormat(void)
{
    switch (state.settings.recWavFormat) {
        case REC_WAV_ADPCM:
            return REC_FORMAT_ADPCM;
        case REC_WAV_ULAW:
            return REC_FORMAT_ULAW;
        default:
            return REC_FORMAT_PCM;
    }
}

uint8_t recorder_rawFormat(const bool mic)
{
    const settings_t *s = &state.settings;
    const uint8_t choice = mic ? s->recMemoFormat : s->recFmFormat;

    switch (choice) {
        case REC_CHOICE_CODEC2:
            return REC_FORMAT_CODEC2;
        case REC_CHOICE_AMBE:
            return REC_FORMAT_AMBE;
        case REC_CHOICE_ULAW:
            return REC_FORMAT_ULAW;
        default:
            return wavFormat();
    }
}

static uint8_t encoderFormat(const uint8_t kind)
{
    return recorder_rawFormat(kind == ENC_MIC);
}

/*
 * Samples to ADPCM blocks, each queued once full.
 */
static void pushAdpcm(struct adpcmCapture *capture, const uint8_t samples)
{
    recQueue_adpcm(&rec->queue, &capture->call, capture->encoder.block,
                   samples, getTick(), capture->hang);
    rec->status.dropped = rec->queue.dropped;
}

/* The recorder mutex orders a partial block before a session boundary. */
static void finishAdpcm(struct adpcmCapture *capture)
{
    if (!capture->active)
        return;

    const size_t samples = imaAdpcm_finish(&capture->encoder);
    if (samples != 0)
        pushAdpcm(capture, (uint8_t)samples);
    capture->active = false;
}

static void queueAdpcm(struct adpcmCapture *capture, const struct recCall *call,
                       const int16_t *samples, const size_t count,
                       const bool allowed)
{
    struct recCall c;
    uint32_t hang = 0;
    size_t done = 0;

    pthread_mutex_lock(&rec->mutex);
    if (!allowed) {
        pthread_mutex_unlock(&rec->mutex);
        return;
    }
    const bool take = prepareCall(call, &c, &hang);
    if (capture->active
        && (!take || (hang != capture->hang)
            || !recQueue_sameCall(&capture->call, &c)))
        finishAdpcm(capture);
    if (!take) {
        pthread_mutex_unlock(&rec->mutex);
        return;
    }

    if (!capture->active) {
        imaAdpcm_encodeReset(&capture->encoder);
        capture->call = c;
        capture->hang = hang;
        capture->active = true;
    }

    while (done < count) {
        done += imaAdpcm_encode(&capture->encoder, samples + done,
                                count - done);
        if (imaAdpcm_blockEnd(&capture->encoder))
            pushAdpcm(capture, IMA_ADPCM_BLOCK_SAMPLES);
    }
    pthread_mutex_unlock(&rec->mutex);
}

void recorder_fmTxBlock(const int16_t *samples, size_t count)
{
    struct recCall call;
    uint8_t frame[REC_FRAME_MAX];

    if ((rec == NULL) || (count != REC_FRAME_SAMPLES))
        return;

    memset(&call, 0, sizeof(call));
    call.mode = OPMODE_FM;
    call.flags = REC_FLAG_TX;
    call.format = encoderFormat(ENC_FM);
    if (!recFile_isWav(call.format))
        call.format = wavFormat();

    if (call.format != REC_FORMAT_ADPCM) {
        pthread_mutex_lock(&rec->mutex);
        finishAdpcm(&rec->txAdpcm);
        pthread_mutex_unlock(&rec->mutex);
        recFile_packWav(call.format, samples, count, frame);
        queueFrame(&call, frame);
        return;
    }

    queueAdpcm(&rec->txAdpcm, &call, samples, count, true);
}

void recorder_fmTxEnd(void)
{
    if (rec == NULL)
        return;

    pthread_mutex_lock(&rec->mutex);
    finishAdpcm(&rec->txAdpcm);
    pthread_mutex_unlock(&rec->mutex);
}

/*
 * Can the vocoder of a raw source format run in this mode: the Codec2
 * codec belongs to M17, the DMR codec to DMR, DMR2, YSF, NXDN and D-STAR.
 */
static bool encoderFree(const uint8_t format, const uint8_t opMode)
{
    switch (format) {
        case REC_FORMAT_CODEC2:
            return opMode != OPMODE_M17;
#ifdef CONFIG_DMR
        case REC_FORMAT_AMBE:
            return (opMode != OPMODE_DMR) && (opMode != OPMODE_DMR2)
                && (opMode != OPMODE_YSF) && (opMode != OPMODE_NXDN)
                && (opMode != OPMODE_DSTAR);
#endif
        case REC_FORMAT_PCM:
        case REC_FORMAT_ULAW:
        case REC_FORMAT_ADPCM:
            return true;
        default:
            return false;
    }
}

/*
 * Frames of the WAV capture thread. Received FM only with the squelch open.
 */
static void captureFrame(const uint8_t *frame, size_t len)
{
    const bool take = (rec->encCall.flags & REC_FLAG_MIC)
                      || rtx_rxSquelchOpen();

    if (rec->encCall.format == REC_FORMAT_ADPCM)
        queueAdpcm(&rec->rxAdpcm, &rec->encCall, (const int16_t *)frame,
                   len / sizeof(int16_t), take);
    else if (take)
        queueFrame(&rec->encCall, frame);
}

static void stopEncoder(void)
{
    if (!rec->encRunning)
        return;

    switch (rec->encVoc) {
        case VOC_CODEC2:
            codec_stop(rec->encPath);
            codec_terminate();
            break;
#ifdef CONFIG_DMR
        case VOC_DMR:
            dmrCodec_stop();
            if (rec->encOwnDmr)
                dmrCodec_terminate();
            break;
#endif
        default:
            recCapture_stop();
            pthread_mutex_lock(&rec->mutex);
            finishAdpcm(&rec->rxAdpcm);
            pthread_mutex_unlock(&rec->mutex);
            break;
    }

    trace_event("rec enc stop");
    audioPath_release(rec->encPath);
    rec->encPath = -1;
    rec->encRunning = false;
    rec->encOwnDmr = false;
}

/*
 * A frame of the Codec2 encoder, on its thread: straight to the queue, as
 * the WAV capture does, since this thread may be writing flash for longer
 * than the encoder's own queue holds.
 */
static void codecFrame(const uint8_t *frame)
{
    // encCall is set before the encoder starts, encKind after
    if (((rec->encCall.flags & REC_FLAG_MIC) != 0) || rtx_rxSquelchOpen())
        queueFrame(&rec->encCall, frame);
}

/*
 * Sample rate of the WAV recordings, from the audio_rate setting.
 */
static uint16_t wavRate(void)
{
    return (uint16_t)audioRate_hzOf(state.settings.audioRate);
}

static bool runEncoder(const uint8_t format, const pathId path)
{
    switch (format) {
        case REC_FORMAT_CODEC2:
            codec_init();
            if (codec_startEncodeTap(path, codecFrame))
                return true;
            codec_terminate();
            return false;
#ifdef CONFIG_DMR
        case REC_FORMAT_AMBE:
            if (dmrCodec_init(&ambe_ops) < 0)
                return false;
            if (dmrCodec_startEncode(path) == 0) {
                rec->encOwnDmr = true;
                return true;
            }
            dmrCodec_terminate();
            return false;
#endif
        default:
            return recCapture_start(path, format, rec->encCall.rate,
                                  captureFrame) == 0;
    }
}

static bool startEncoder(const uint8_t kind)
{
    const enum AudioSource src = (kind == ENC_MIC) ? SOURCE_MIC : SOURCE_RTX;
    const uint8_t format = encoderFormat(kind);

    if (txWanted() || !encoderFree(format, rec->opMode))
        return false;

    audioLoop_yield();
    pathId path = audioPath_request(src, SINK_MCU, PRIO_RX);
    trace_event("rec enc k%u f%u path %d", kind, format, (int)path);
    if (path < 0)
        return false;

    memset(&rec->encCall, 0, sizeof(rec->encCall));
    rec->encCall.format = format;
    if (recFile_isWav(format))
        rec->encCall.rate = wavRate();
    if (kind == ENC_MIC) {
        rec->encCall.flags = REC_FLAG_MIC;
    } else {
        rec->encCall.mode = OPMODE_FM;
        rec->encCall.flags = REC_FLAG_RX;
    }

    if (!runEncoder(format, path)) {
        trace_event("rec enc start failed");
        audioPath_release(path);
        return false;
    }

    rec->encPath = path;
    rec->encKind = kind;
    rec->encVoc = (format == REC_FORMAT_CODEC2) ? VOC_CODEC2 :
                  (format == REC_FORMAT_AMBE)   ? VOC_DMR :
                                                  VOC_WAV;
    rec->encRunning = true;
    return true;
}

/*
 * FM received audio is kept for the hang time after the squelch closes, so
 * a squelch that flickers does not restart the codec thread.
 */
static bool fmWanted(const long long now)
{
    if ((rec->opMode != OPMODE_FM) || txWanted())
        return false;

    pthread_mutex_lock(&rec->mutex);
    bool manual = rec->manual;
    pthread_mutex_unlock(&rec->mutex);

    const settings_t *s = &state.settings;
    const uint8_t dir = manual ? s->recManualDir : s->recAuto;
    bool wanted = ((dir & REC_DIR_RX) != 0) && (manual || s->recFm);
#ifdef CONFIG_PARROT
    wanted = wanted || (rec->overs.longest != 0);
#endif
    if (!wanted)
        return false;

    if (rtx_rxSquelchOpen()) {
        rec->sqlClosedAt = 0;
        return true;
    }

    if (rec->sqlClosedAt == 0)
        rec->sqlClosedAt = now;

    const uint32_t hang = hangNow();
    return (now - rec->sqlClosedAt) < (long long)hang;
}

/*
 * Frames of the vocoder encoders; the WAV capture hands its own over.
 */
static void takeEncoded(void)
{
    const bool take = (rec->encKind == ENC_MIC) || rtx_rxSquelchOpen();
    uint8_t frame[SEND_FRAME_MAX];

    if (rec->encVoc == VOC_CODEC2) {
        // codec_queueEmpty() is true for a codec running on another path,
        // as a voice prompt that took it over: its frames are not ours
        while (!codec_queueEmpty(rec->encPath)) {
            if (codec_popFrame(frame, false) < 0)
                break;
            if (take)
                queueFrame(&rec->encCall, frame);
        }
    }
#ifdef CONFIG_DMR
    else if (rec->encVoc == VOC_DMR) {
        while (dmrCodec_queued() > 0) {
            if (dmrCodec_popFrame(frame) < 0)
                break;
            if (take)
                queueFrame(&rec->encCall, frame);
        }
    }
#endif
}

static bool encoderAlive(void)
{
    if (audioPath_getStatus(rec->encPath) != PATH_OPEN)
        return false;

    switch (rec->encVoc) {
        case VOC_CODEC2:
            return codec_running();
#ifdef CONFIG_DMR
        case VOC_DMR:
            return dmrCodec_running();
#endif
        default:
            return recCapture_running();
    }
}

static void stepEncoder(const long long now)
{
    pthread_mutex_lock(&rec->mutex);
    bool memo = rec->memo;
    pthread_mutex_unlock(&rec->mutex);

    if (memo && txWanted()) {
        trace_event("rec memo: tx wanted");
        endSession();
        memo = false;
    }

    bool want = memo || fmWanted(now);
    uint8_t kind = memo ? ENC_MIC : ENC_FM;

    pthread_mutex_lock(&rec->vocMutex);

    // A format setting changed while the encoder runs restarts it
    if (rec->encRunning
        && (!want || (rec->encKind != kind)
            || (rec->encCall.format != encoderFormat(kind))))
        stopEncoder();

    if (want && !rec->encRunning && (now >= rec->encRetryAt)) {
        if (!startEncoder(kind))
            rec->encRetryAt = now + START_RETRY_MS;
    }

    bool died = false;
    if (rec->encRunning) {
        takeEncoded();
        died = !encoderAlive();
        if (died)
            stopEncoder();
    }

    pthread_mutex_unlock(&rec->vocMutex);

    // A memo ends when the microphone is taken (TX) or the codec is lost
    if (died && memo)
        endSession();
}

/*
 * Playback, recorder thread. Vocoder calls under vocMutex, file reads not.
 */
static uint8_t vocoderFor(const uint8_t format, const uint8_t opMode)
{
    if (format == REC_FORMAT_CODEC2)
        return VOC_CODEC2;

    (void)opMode;
    if (recFile_isWav(format))
        return VOC_WAV;

#ifdef CONFIG_DMR
    // Two modes hold the codec thread with a vocoder of their own
    if ((format == REC_FORMAT_AMBE) && (opMode != OPMODE_DMR2)
        && (opMode != OPMODE_DSTAR))
        return VOC_DMR;
#endif

    return VOC_NONE;
}

/*
 * A WAV plays at its own rate, 8 or 16 kHz, in blocks of 20 ms: one or two
 * frames, both halves of the stream.
 */
static bool startWav(struct playback *p)
{
    const uint32_t rate = (p->hdr.rate != 0) ? p->hdr.rate : REC_RATE_8K;
    uint32_t outRate = rate;

    p->blockFrames = (uint8_t)(rate / REC_RATE_8K);
    p->dec = NULL;
    // A speaker slower than the file: each block decimated, low-pass first
    if (outRate > CONFIG_SPEAKER_RATE_MAX) {
        outRate = CONFIG_SPEAKER_RATE_MAX;
        p->dec = audioDecimator_createRatio((uint8_t)(rate / outRate), true);
        if (p->dec == NULL)
            return false;
    }

    const size_t outFrames = outRate / REC_RATE_8K;
    imaAdpcm_decodeReset(&p->adpcm);
    memset(p->wav, 0, sizeof(p->wav));
    p->stream = audioStream_start(p->path, p->wav,
                                  outFrames * REC_FRAME_SAMPLES * 2, outRate,
                                  STREAM_OUTPUT | BUF_CIRC_DOUBLE);
    if (p->stream < 0) {
        audioDecimator_destroy(p->dec);
        p->dec = NULL;
    }

    return p->stream >= 0;
}

/*
 * Where a block of the file is written: the stream's idle half, or the
 * buffer it is decimated from.
 */
static int16_t *blockBuffer(struct playback *p, stream_sample_t *out)
{
    return (p->dec != NULL) ? p->wide : out;
}

/*
 * With a decimator, the block into the stream's idle half.
 */
static void finishBlock(struct playback *p, stream_sample_t *out)
{
    const size_t count = p->blockFrames * REC_FRAME_SAMPLES;

    for (size_t i = 0; (p->dec != NULL) && (i < count); i++) {
        if (audioDecimator_step(p->dec, &p->wide[i]))
            *out++ = p->wide[i];
    }
}

static bool startVocoder(struct playback *p)
{
    if (txWanted())
        return false;

    p->path = audioPath_request(SOURCE_MCU, SINK_SPK, PRIO_PROMPT);
    if (p->path < 0)
        return false;

    if (p->vocoder == VOC_WAV) {
        if (startWav(p))
            return true;
    } else if (p->vocoder == VOC_CODEC2) {
        codec_init();
        if (codec_startDecode(p->path))
            return true;
        codec_terminate();
    }
#ifdef CONFIG_DMR
    else {
        const bool ownsCodec = (rec->opMode == OPMODE_DMR)
                            || (rec->opMode == OPMODE_YSF)
                            || (rec->opMode == OPMODE_NXDN);
        p->ownDmrInit = !ownsCodec;
        if (!p->ownDmrInit || (dmrCodec_init(&ambe_ops) == 0)) {
            if (dmrCodec_startDecode(p->path) == 0)
                return true;
        }
        if (p->ownDmrInit)
            dmrCodec_terminate();
        p->ownDmrInit = false;
    }
#endif

    audioPath_release(p->path);
    p->path = -1;
    return false;
}

static void stopVocoder(struct playback *p)
{
    if (p->vocoder == VOC_WAV) {
        audioStream_terminate(p->stream);
        p->stream = -1;
        audioDecimator_destroy(p->dec);
        p->dec = NULL;
    } else if (p->vocoder == VOC_CODEC2) {
        codec_stop(p->path);
        codec_terminate();
    }
#ifdef CONFIG_DMR
    else if (p->vocoder == VOC_DMR) {
        dmrCodec_stop();
        if (p->ownDmrInit)
            dmrCodec_terminate();
    }
#endif

    if (p->path >= 0)
        audioPath_release(p->path);

    p->path = -1;
    p->vocoder = VOC_NONE;
    p->ownDmrInit = false;
}

static void stopPlayback(void)
{
    struct playback *p = &rec->play;

    if (p->file == NULL)
        return;

    pthread_mutex_lock(&rec->vocMutex);
    stopVocoder(p);
    pthread_mutex_unlock(&rec->vocMutex);

    fs_close(p->file);
    p->file = NULL;
    setStatus(RECORDER_IDLE, "", 0);
}

/*
 * Open a recording and read its header.
 */
static int openRecording(struct fsFile **file, const char *path,
                         struct recHeader *hdr)
{
    // A WAV header, with its "orvr" chunk, is longer than the recorder's
    uint8_t buf[REC_HEADER_MAX];

    int ret = fs_open(file, path, FS_O_READ);
    if (ret < 0)
        return ret;

    ret = fs_read(*file, buf, sizeof(buf));
    if (ret >= 0)
        ret = recFile_parseHeader(buf, (size_t)ret, hdr);
    if (ret == 0)
        ret = fs_seek(*file, hdr->headerSize);

    if (ret < 0) {
        fs_close(*file);
        *file = NULL;
    }

    return (ret < 0) ? ret : 0;
}

static void startPlayback(const char *path)
{
    struct playback *p = &rec->play;

    stopPlayback();
    if (openRecording(&p->file, path, &p->hdr) < 0)
        return;

    p->bufFrames = 0;
    p->bufNext = 0;
    p->eof = false;
    p->drainBlocks = 0;
    p->samplesLeft = recFile_adpcmSamples(&p->hdr);
    p->rxBusy = rtx_rxActivity();

    pthread_mutex_lock(&rec->vocMutex);
    p->vocoder = vocoderFor(p->hdr.format, rec->opMode);
    bool ok = (p->vocoder != VOC_NONE) && startVocoder(p);
    if (!ok)
        p->vocoder = VOC_NONE;
    pthread_mutex_unlock(&rec->vocMutex);

    if (!ok) {
        fs_close(p->file);
        p->file = NULL;
        return;
    }

    setStatus(RECORDER_PLAYING, baseName(path), 0);
}

static void readFrames(struct playback *p)
{
    const size_t size = recFile_frameSize(p->hdr.format);

    int ret = fs_read(p->file, p->buf, size * PLAY_CHUNK_FRAMES);
    if (ret <= 0) {
        p->eof = true;
        return;
    }

    p->bufFrames = (size_t)ret / size;
    p->bufNext = 0;
    if (p->bufFrames == 0)
        p->eof = true;
}

/*
 * Queue the next frame to the decoder: false if it has no room now.
 */
static bool pushFrame(struct playback *p, const uint8_t *frame)
{
    if (p->vocoder == VOC_CODEC2)
        return codec_pushFrame(frame, false) == 0;

#ifdef CONFIG_DMR
    if (dmrCodec_queued() >= DMR_QUEUE_AHEAD)
        return false;
    return dmrCodec_pushFrame(frame) == 0;
#else
    return false;
#endif
}

static bool decoderRunning(const struct playback *p)
{
    if (p->vocoder == VOC_CODEC2)
        return codec_running();
#ifdef CONFIG_DMR
    if (p->vocoder == VOC_DMR)
        return dmrCodec_running();
#endif
    return false;
}

static bool decoderDrained(const struct playback *p)
{
    if (p->vocoder == VOC_CODEC2)
        return codec_queueEmpty(p->path);
#ifdef CONFIG_DMR
    if (p->vocoder == VOC_DMR)
        return dmrCodec_queued() == 0;
#endif
    return true;
}

/*
 * The next frame of a WAV from the chunk read, NULL when there is none. A
 * chunk is 8 frames, so the two frames of a block of 16 kHz never straddle
 * two reads: the first stays valid.
 */
static const uint8_t *nextWavFrame(struct playback *p)
{
    if ((p->bufNext >= p->bufFrames) && !p->eof)
        readFrames(p);
    if (p->bufNext >= p->bufFrames)
        return NULL;

    return p->buf + (p->bufNext++ * recFile_frameSize(p->hdr.format));
}

/*
 * Copy, outside vocMutex, the ADPCM blocks the next count samples need
 * beyond what is left of the loaded one: at most PLAY_STAGE_BLOCKS, as a
 * block holds more than a frame. Returns the samples there will be.
 */
static size_t stageAdpcm(struct playback *p, uint8_t *staged,
                         const size_t count)
{
    size_t have = IMA_ADPCM_BLOCK_SAMPLES - p->adpcm.next;

    *staged = 0;
    while ((have < count) && (*staged < PLAY_STAGE_BLOCKS)) {
        const uint8_t *block = nextWavFrame(p);
        if (block == NULL)
            break;
        memcpy(p->stage[(*staged)++], block, IMA_ADPCM_BLOCK_BYTES);
        have += IMA_ADPCM_BLOCK_SAMPLES;
    }

    return (have < count) ? have : count;
}

static void decodeAdpcm(struct playback *p, stream_sample_t *out,
                        const size_t count)
{
    size_t done = 0;
    uint8_t next = 0;

    while (done < count) {
        if (imaAdpcm_blockEnd(&p->adpcm))
            imaAdpcm_load(&p->adpcm, p->stage[next++]);
        done += imaAdpcm_decode(&p->adpcm, out + done, count - done);
    }
}

/*
 * One 20 ms block of an ADPCM WAV: whole blocks of the file are no frames
 * of 160 samples, so it is decoded as a stream.
 */
static bool feedAdpcm(struct playback *p, const bool paused)
{
    const size_t want = p->blockFrames * REC_FRAME_SAMPLES;
    size_t requested = want;
    uint8_t staged = 0;
    size_t count = 0;

    if (!paused) {
        if (requested > p->samplesLeft)
            requested = p->samplesLeft;
        count = stageAdpcm(p, &staged, requested);
        if (count == 0) {
            if (p->drainBlocks == PLAY_DRAIN_BLOCKS)
                return false;
            p->drainBlocks++;
        }
    }

    pthread_mutex_lock(&rec->vocMutex);
    const streamId id = p->stream;
    stream_sample_t *out = NULL;
    if (p->vocoder == VOC_WAV)
        out = outputStream_getIdleBuffer(id);
    if (out == NULL) {
        pthread_mutex_unlock(&rec->vocMutex);
        return false;
    }
    int16_t *block = blockBuffer(p, out);
    decodeAdpcm(p, block, count);
    p->samplesLeft -= count;
    memset(block + count, 0, (want - count) * sizeof(stream_sample_t));
    finishBlock(p, out);
    pthread_mutex_unlock(&rec->vocMutex);

    if (count > 0) {
        pthread_mutex_lock(&rec->mutex);
        countSamples(p->hdr.rate, count);
        pthread_mutex_unlock(&rec->mutex);
    }

    return outputStream_sync(id, true);
}

/*
 * One 20 ms block of a WAV, one frame at 8 kHz and two at 16 kHz, to the
 * idle half of the stream, silence while paused or where the file ends;
 * blocks until the stream wants the next. Returns false when the playback
 * is over.
 */
static bool feedWav(struct playback *p, const bool paused)
{
    const uint8_t *frames[2] = { NULL, NULL };
    uint8_t played = 0;

    if (p->hdr.format == REC_FORMAT_ADPCM)
        return feedAdpcm(p, paused);

    if (!paused) {
        for (uint8_t i = 0; i < p->blockFrames; i++) {
            frames[i] = nextWavFrame(p);
            if (frames[i] != NULL)
                played++;
        }
        if (played == 0)
            return false;
    }

    // The rtx thread may stop the stream (recorder_releaseVocoders())
    pthread_mutex_lock(&rec->vocMutex);
    const streamId id = p->stream;
    stream_sample_t *out = NULL;
    if (p->vocoder == VOC_WAV)
        out = outputStream_getIdleBuffer(id);
    if (out == NULL) {
        pthread_mutex_unlock(&rec->vocMutex);
        return false;
    }
    int16_t *block = blockBuffer(p, out);
    for (uint8_t i = 0; i < p->blockFrames; i++) {
        stream_sample_t *dst = block + (i * REC_FRAME_SAMPLES);
        if (frames[i] == NULL)
            memset(dst, 0, REC_FRAME_SAMPLES * sizeof(stream_sample_t));
        else
            recFile_unpackWav(p->hdr.format, frames[i], REC_FRAME_SAMPLES, dst);
    }
    finishBlock(p, out);
    pthread_mutex_unlock(&rec->vocMutex);

    if (played > 0) {
        pthread_mutex_lock(&rec->mutex);
        for (uint8_t i = 0; i < played; i++)
            countFrame(p->hdr.rate);
        pthread_mutex_unlock(&rec->mutex);
    }

    return outputStream_sync(id, true);
}

/*
 * Feed the decoder. Returns false when the playback is over.
 */
static bool feedDecoder(struct playback *p)
{
    const size_t size = recFile_frameSize(p->hdr.format);
    uint32_t pushed = 0;

    for (;;) {
        if ((p->bufNext >= p->bufFrames) && !p->eof)
            readFrames(p);
        if (p->bufNext >= p->bufFrames)
            break;

        pthread_mutex_lock(&rec->vocMutex);
        bool alive = decoderRunning(p);
        bool ok = alive && pushFrame(p, p->buf + (p->bufNext * size));
        pthread_mutex_unlock(&rec->vocMutex);

        if (!alive)
            return false;
        if (!ok)
            break;

        p->bufNext++;
        pushed++;
    }

    if (pushed > 0) {
        pthread_mutex_lock(&rec->mutex);
        rec->status.frames += pushed;
        pthread_mutex_unlock(&rec->mutex);
    }

    if (!p->eof || (p->bufNext < p->bufFrames))
        return true;

    pthread_mutex_lock(&rec->vocMutex);
    bool drained = decoderDrained(p) || !decoderRunning(p);
    pthread_mutex_unlock(&rec->vocMutex);

    return !drained;
}

/*
 * A transmission, or a signal that starts during the playback: one already
 * there when it began (a squelch left open) does not end it.
 */
static bool playbackInterrupted(struct playback *p)
{
    if (txWanted())
        return true;

    const bool active = rtx_rxActivity();
    const bool started = active && !p->rxBusy;
    p->rxBusy = active;

    return state.settings.recRxStopsPlay && started;
}

static void stepPlayback(void)
{
    char path[REC_PATH_SIZE];

    pthread_mutex_lock(&rec->mutex);
    bool stop = rec->stopPlay;
    rec->stopPlay = false;
    memcpy(path, rec->playReq, sizeof(path));
    rec->playReq[0] = '\0';
    pthread_mutex_unlock(&rec->mutex);

    if (stop)
        stopPlayback();
    if (path[0] != '\0')
        startPlayback(path);

    struct playback *p = &rec->play;
    if (p->file == NULL)
        return;

    pthread_mutex_lock(&rec->mutex);
    const bool paused = rec->paused;
    pthread_mutex_unlock(&rec->mutex);

    bool more = true;
    if (playbackInterrupted(p))
        more = false;
    else if (p->vocoder == VOC_WAV)
        more = feedWav(p, paused);
    else if (!paused)
        more = feedDecoder(p);

    if (!more)
        stopPlayback();
}

/*
 * Sending a recording, recorder thread: the file is read into the ring,
 * the OpModes take it with recorder_txPeek() and recorder_txDrop().
 */
static uint8_t sendFormat(const uint8_t opMode)
{
    switch (opMode) {
        case OPMODE_M17:
        case OPMODE_DMR2:
            return REC_FORMAT_CODEC2;
        case OPMODE_DMR:
            return REC_FORMAT_AMBE;
        default:
            return REC_FORMAT_NONE;
    }
}

/*
 * Can a recording of this format be sent in this mode: a WAV file in all of
 * them, an encoded one in the mode of its codec or, through the MCU, in FM.
 */
static bool sendAccepts(const uint8_t format, const uint8_t opMode)
{
#ifdef CONFIG_FM_TX_MCU
    if (opMode == OPMODE_FM)
        return vocoderFor(format, opMode) != VOC_NONE;
#endif
    const uint8_t sent = sendFormat(opMode);
    return (sent != REC_FORMAT_NONE)
        && ((format == sent) || recFile_isWav(format));
}

/*
 * Whether a codec converts a file of this format to send it in this mode.
 */
static bool sendConverts(const uint8_t format, const uint8_t opMode)
{
    return (opMode == OPMODE_FM) != recFile_isWav(format);
}

static bool modeSends(const uint8_t opMode)
{
#ifdef CONFIG_FM_TX_MCU
    if (opMode == OPMODE_FM)
        return true;
#endif
    return sendFormat(opMode) != REC_FORMAT_NONE;
}

static void endSend(void)
{
    struct send *sd = &rec->send;

    // Its codec thread reads what is freed below
    pthread_mutex_lock(&rec->vocMutex);
    stopPipe();
    pthread_mutex_unlock(&rec->vocMutex);

    pthread_mutex_lock(&rec->mutex);
    rec->sending = false;
#ifdef CONFIG_PARROT
    struct morseSend *morse = rec->morse;
    rec->morse = NULL;
#endif
    uint8_t *converted = rec->pipe.ring;
    memset(&rec->pipe, 0, sizeof(rec->pipe));
    sd->count = 0;
    uint8_t *ring = sd->ring;
    struct audioDecimator *dec = sd->dec;
    sd->ring = NULL;
    sd->dec = NULL;
    pthread_mutex_unlock(&rec->mutex);
    free(ring);
    free(converted);
    audioDecimator_destroy(dec);
#ifdef CONFIG_PARROT
    if (morse != NULL) {
        free(morse);
        setStatus(RECORDER_IDLE, "", 0);
    }
#endif

    if (sd->file == NULL)
        return;

    fs_close(sd->file);
    sd->file = NULL;
    setStatus(RECORDER_IDLE, "", 0);
}

/*
 * Read frames into the free part of the ring. File reads outside the
 * mutex, the copy in it.
 */
static void fillChunk(struct send *sd, const size_t room)
{
    uint8_t buf[REC_FRAME_MAX];
    size_t want = sizeof(buf) / sd->frameSize;

    if (want > room)
        want = room;

    const int ret = fs_read(sd->file, buf, want * sd->frameSize);
    const size_t frames = (ret > 0) ? ((size_t)ret / sd->frameSize) : 0;
    if (frames < want)
        sd->eof = true;

    pthread_mutex_lock(&rec->mutex);
    for (size_t i = 0; i < frames; i++) {
        const size_t slot = (sd->head + sd->count) % sd->slots;
        memcpy(sd->ring + (slot * sd->frameSize), buf + (i * sd->frameSize),
               sd->frameSize);
        sd->count++;
    }
    pthread_mutex_unlock(&rec->mutex);
}

static void fillSendRing(struct send *sd)
{
    while (!sd->eof) {
        pthread_mutex_lock(&rec->mutex);
        const size_t room = sd->slots - sd->count;
        pthread_mutex_unlock(&rec->mutex);

        if (room == 0)
            break;
        fillChunk(sd, room);
    }
}

/*
 * The ring of what a codec makes of the file, if one is needed.
 */
static bool preparePipe(const uint8_t format)
{
    struct sendPipe *pp = &rec->pipe;
    const uint8_t opMode = rec->opMode;

    if (!sendConverts(format, opMode))
        return true;

    if (opMode == OPMODE_FM) {
        pp->unitSize = REC_FRAME_SAMPLES * sizeof(int16_t);
        pp->slots = SEND_OUT_BLOCKS;
    } else {
        pp->unitSize = recFile_frameSize(sendFormat(opMode));
        pp->slots = SEND_OUT_FRAMES;
    }

    pp->ring = malloc(pp->slots * pp->unitSize);
    return pp->ring != NULL;
}

static void startSend(const char *path)
{
    struct send *sd = &rec->send;
    struct recHeader hdr;

    endSend();
    if (openRecording(&sd->file, path, &hdr) < 0)
        return;

    sd->frameSize = (uint16_t)recFile_frameSize(hdr.format);
    sd->rate = hdr.rate;
    sd->dec = NULL;
    sd->slots = recFile_isWav(hdr.format) ? SEND_WAV_FRAMES : SEND_RING_FRAMES;
    sd->ring = NULL;
    if (sendAccepts(hdr.format, rec->opMode))
        sd->ring = malloc((size_t)sd->slots * sd->frameSize);
    // What is transmitted stays at 8 kHz: a wide band file is decimated
    if ((sd->ring != NULL) && (hdr.rate == REC_RATE_16K)) {
        sd->dec = audioDecimator_createRatio(2, true);
        if (sd->dec == NULL) {
            free(sd->ring);
            sd->ring = NULL;
        }
    }
    if ((sd->ring == NULL) || !preparePipe(hdr.format)) {
        endSend();
        return;
    }

    sd->format = hdr.format;
    sd->samplesLeft = recFile_adpcmSamples(&hdr);
    imaAdpcm_decodeReset(&sd->adpcm);
    sd->adpcmLoaded = false;
    sd->head = 0;
    sd->count = 0;
    sd->eof = false;
    fillSendRing(sd);

    pthread_mutex_lock(&rec->mutex);
    sd->lastTake = getTick();
    rec->sending = true;
    pthread_mutex_unlock(&rec->mutex);
    setStatus(RECORDER_SENDING, baseName(path), 0);
}

/*
 * A send ends at the end of the file, when the PTT is pressed (the
 * microphone takes over on the next press), on a mode change, or when no
 * OpMode takes its frames (TX refused or locked).
 */
static void stepSend(const long long now)
{
    struct send *sd = &rec->send;
    char path[REC_PATH_SIZE];

    pthread_mutex_lock(&rec->mutex);
    memcpy(path, rec->sendReq, sizeof(path));
    rec->sendReq[0] = '\0';
    const bool stopped = (sd->file != NULL) && !rec->sending;
    const long long lastTake = sd->lastTake;
    const bool over = sendOver(sd);
    const bool convert = rec->pipe.wanted;
    pthread_mutex_unlock(&rec->mutex);

    if (stopped)
        endSend();

    // The values read above are of the send before: judge a new one next
    if (path[0] != '\0') {
        startSend(path);
        return;
    }
#ifdef CONFIG_PARROT
    if (rec->morse != NULL) {
        if (!rec->sending || ((now - lastTake) > SEND_STALL_MS)
            || (rec->opMode != OPMODE_FM) || platform_getPttStatus())
            endSend();
        return;
    }
#endif
    if (sd->file == NULL)
        return;

    const bool stall = (now - lastTake) > SEND_STALL_MS;
    const bool wrongMode = !modeSends(rec->opMode);
    if (over || stall || wrongMode || platform_getPttStatus()) {
        endSend();
        return;
    }

    fillSendRing(sd);
    if (convert)
        startPipe(sd);
}

/*
 * The thread.
 */
static bool busy(void)
{
    pthread_mutex_lock(&rec->mutex);
    bool active = rec->manual || rec->memo || rec->queue.open
               || (rec->queue.count > 0);
    pthread_mutex_unlock(&rec->mutex);

    return active || rec->encRunning || (rec->file != NULL)
        || (rec->play.file != NULL) || (rec->send.file != NULL)
        || rtx_rxSquelchOpen();
}

static void updateAutoFlag(void)
{
    const bool on = state.settings.recAuto != REC_DIR_OFF;
    const bool shown = (rec->status.flags & RECORDER_FLAG_AUTO) != 0;

    if (on == shown)
        return;

    pthread_mutex_lock(&rec->mutex);
    rec->status.flags ^= RECORDER_FLAG_AUTO;
    changed();
    pthread_mutex_unlock(&rec->mutex);
}

static void *recorderThread(void *arg)
{
    (void)arg;

    memprof_registerThread("recorder");
    while (!rec->quit) {
        const long long now = getTick();

        trace_alive(TRACE_RECORDER);
        updateAutoFlag();
        stepEncoder(now);
        drainQueue(now);
        maintainFile(now);
        stepPlayback();
        stepSend(now);
#ifdef CONFIG_PARROT
        cleanOvers();
#endif

        // A WAV playback is paced by its stream
        if ((rec->play.file == NULL) || (rec->play.vocoder != VOC_WAV))
            sleepFor(0u, busy() ? BUSY_PERIOD_MS : IDLE_PERIOD_MS);
    }

    stopPlayback();
    endSend();
    pthread_mutex_lock(&rec->vocMutex);
    stopEncoder();
    pthread_mutex_unlock(&rec->vocMutex);
    pthread_mutex_lock(&rec->mutex);
    finishAdpcm(&rec->txAdpcm);
    recQueue_end(&rec->queue);
    pthread_mutex_unlock(&rec->mutex);
    drainQueue(getTick());
    closeFile();

    memprof_finishThread();
    return NULL;
}

int recorder_init(void)
{
    pthread_attr_t attr;

    rec = calloc(1, sizeof(*rec));
    if (rec == NULL)
        return -ENOMEM;

    pthread_mutex_init(&rec->mutex, NULL);
    pthread_mutex_init(&rec->vocMutex, NULL);
    recQueue_init(&rec->queue, queueRing, CONFIG_RECORDER_QUEUE);
    rec->encPath = -1;
    rec->play.path = -1;
    rec->play.stream = -1;
    rec->opMode = OPMODE_NONE;
#ifdef CONFIG_PARROT
    rec->overs.clean = true;
#endif

    // Before anybody can write there: a file just created is empty too
    while (removeEmpty())
        ;

    pthread_attr_init(&attr);
#ifdef _MIOSIX
    struct sched_param param;
    pthread_attr_setstack(&attr, threadMemory, sizeof(threadMemory));
    param.sched_priority = THREAD_PRIO_LOW;
    pthread_attr_setschedparam(&attr, &param);
#endif

    if (pthread_create(&rec->thread, &attr, recorderThread, NULL) != 0) {
        free(rec);
        rec = NULL;
        return -ENOMEM;
    }

    return 0;
}

void recorder_terminate(void)
{
    if (rec == NULL)
        return;

    rec->quit = true;
    pthread_join(rec->thread, NULL);
    pthread_mutex_destroy(&rec->mutex);
    pthread_mutex_destroy(&rec->vocMutex);
    free(rec);
    rec = NULL;
}

/*
 * Called by the rtx thread: stop the vocoders now, the thread closes the
 * files at its next step.
 */
static void releaseVocoders(void)
{
    struct playback *p = &rec->play;

    pthread_mutex_lock(&rec->vocMutex);
    stopEncoder();
    if (p->vocoder != VOC_NONE)
        stopVocoder(p);
    stopPipe();
    pthread_mutex_unlock(&rec->vocMutex);
}

void recorder_releaseVocoders(void)
{
    if (rec == NULL)
        return;

    releaseVocoders();

    pthread_mutex_lock(&rec->mutex);
    if (rec->memo) {
        rec->memo = false;
        rec->status.flags &= ~RECORDER_FLAG_MEMO;
        recQueue_end(&rec->queue);
        changed();
    }
    pthread_mutex_unlock(&rec->mutex);
}

void recorder_modeChange(const uint8_t opMode)
{
    if (rec == NULL)
        return;

    pthread_mutex_lock(&rec->vocMutex);
    rec->opMode = opMode;
    pthread_mutex_unlock(&rec->vocMutex);

    recorder_releaseVocoders();

    // A file holds one mode, and a send is of one
    pthread_mutex_lock(&rec->mutex);
    recQueue_end(&rec->queue);
    rec->sending = false;
    pthread_mutex_unlock(&rec->mutex);
}

/*
 * Modes a manual recording takes: those with recorder_frame() taps or the
 * FM encoder (its vocoder free there); a memo where its vocoder is free.
 */
static bool modeRecords(const uint8_t opMode, const bool mic)
{
    if (mic)
        return encoderFree(encoderFormat(ENC_MIC), opMode);
    if (opMode == OPMODE_FM)
        return encoderFree(encoderFormat(ENC_FM), opMode);

    switch (opMode) {
        case OPMODE_FM:
        case OPMODE_M17:
        case OPMODE_DMR:
        case OPMODE_DMR2:
        case OPMODE_NXDN:
        case OPMODE_YSF:
            return true;
        default:
            return false;
    }
}

static int requestRecord(const uint8_t source)
{
    if (rec == NULL)
        return -ENODEV;
    if (source > RECORDER_SOURCE_MIC)
        return -EINVAL;
    if (!fs_isMounted())
        return -ENODEV;

    const bool mic = (source == RECORDER_SOURCE_MIC);
    if (mic && txWanted())
        return -EBUSY;
    if (!modeRecords(rec->opMode, mic))
        return -ENOTSUP;
    if (!spaceLeft())
        return -ENOSPC;

    int ret = 0;
    pthread_mutex_lock(&rec->mutex);
    if ((rec->status.state == RECORDER_PLAYING) || (rec->playReq[0] != '\0')
        || rec->sending || (rec->sendReq[0] != '\0') || (mic && rec->manual)
        || (!mic && rec->memo)) {
        ret = -EBUSY;
    } else {
        finishAdpcm(&rec->rxAdpcm);
        finishAdpcm(&rec->txAdpcm);
        recQueue_end(&rec->queue);
        rec->paused = false;
        if (mic)
            rec->memo = true;
        else
            rec->manual = true;
        rec->status.flags |= mic ? RECORDER_FLAG_MEMO : RECORDER_FLAG_MANUAL;
        rec->status.flags &= ~RECORDER_FLAG_FULL;
        changed();
    }
    pthread_mutex_unlock(&rec->mutex);

    if (ret == 0)
        rec->full = false;

    return ret;
}

int recorder_record(const uint8_t source)
{
    const int ret = requestRecord(source);

    trace_event("rec record src%u: %d", source, ret);
    return ret;
}

void recorder_stop(void)
{
    if (rec == NULL)
        return;

    trace_event("rec stop");
    pthread_mutex_lock(&rec->mutex);
    finishAdpcm(&rec->rxAdpcm);
    finishAdpcm(&rec->txAdpcm);
    recQueue_end(&rec->queue);
    rec->manual = false;
    rec->memo = false;
    rec->paused = false;
    rec->stopPlay = true;
    rec->playReq[0] = '\0';
    rec->sending = false;
    rec->sendReq[0] = '\0';
    rec->status.flags &= ~(RECORDER_FLAG_MANUAL | RECORDER_FLAG_MEMO);
    changed();
    pthread_mutex_unlock(&rec->mutex);
}

int recorder_pause(void)
{
    int ret = 0;

    if (rec == NULL)
        return -ENODEV;

    pthread_mutex_lock(&rec->mutex);
    if (rec->manual || rec->memo || (rec->status.state == RECORDER_PLAYING)) {
        if (!rec->paused) {
            finishAdpcm(&rec->rxAdpcm);
            finishAdpcm(&rec->txAdpcm);
        }
        rec->paused = !rec->paused;
        changed();
    } else {
        ret = -EINVAL;
    }
    pthread_mutex_unlock(&rec->mutex);

    return ret;
}

static int requestSend(const char *path)
{
    struct fsFile *file;
    struct recHeader hdr;

    if ((rec == NULL) || !fs_isMounted())
        return -ENODEV;
    if (strlen(path) >= REC_PATH_SIZE)
        return -ENAMETOOLONG;
    rtx_goHome();
    const rtxStatus_t status = rtx_getCurrentStatus();
    if ((status.txDisable != 0) || state.txDisable || state_rxOnly())
        return -EPERM;
    if (txWanted())
        return -EBUSY;

    int ret = openRecording(&file, path, &hdr);
    if (ret < 0)
        return ret;
    fs_close(file);

    if (!sendAccepts(hdr.format, rec->opMode))
        return -ENOTSUP;

    pthread_mutex_lock(&rec->mutex);
    if (rec->manual || rec->memo || rec->sending
        || (rec->status.state == RECORDER_PLAYING)) {
        ret = -EBUSY;
    } else {
        snprintf(rec->sendReq, sizeof(rec->sendReq), "%s", path);
    }
    pthread_mutex_unlock(&rec->mutex);

    return ret;
}

#ifdef CONFIG_PARROT
static struct morseSend *makeMorse(const char *text, int *error)
{
    struct morseSend *m = calloc(1, sizeof(*m)
                                        + (MORSE_PULSES
                                           * sizeof(struct ook_pulse)));

    *error = -ENOMEM;
    if (m == NULL)
        return NULL;
    if (!cw_encode(text, strlen(text), MORSE_WPM, m->pulse, MORSE_PULSES,
                   &m->count)
        || (m->count == 0)) {
        free(m);
        *error = -EINVAL;
        return NULL;
    }

    m->left = m->pulse[0].duration_us / US_PER_SAMPLE;
    m->cosine = 1.0f;
    return m;
}

int recorder_sendMorse(const char *text)
{
    int ret = 0;

    if (rec == NULL)
        return -ENODEV;
    rtx_goHome();
    if ((rec->opMode != OPMODE_FM) || !modeSends(OPMODE_FM))
        return -ENOTSUP;
    if (state.txDisable || state_rxOnly())
        return -EPERM;
    if (txWanted())
        return -EBUSY;

    struct morseSend *m = makeMorse(text, &ret);
    if (m == NULL)
        return ret;

    pthread_mutex_lock(&rec->mutex);
    const bool taken = rec->manual || rec->memo || rec->sending
                    || (rec->sendReq[0] != '\0') || (rec->morse != NULL)
                    || (rec->send.file != NULL)
                    || (rec->status.state == RECORDER_PLAYING);
    if (taken == false) {
        rec->morse = m;
        rec->send.lastTake = getTick();
        rec->status.state = RECORDER_SENDING;
        rec->status.frames = 0;
        rec->status.name[0] = '\0';
        rec->sending = true;
        changed();
    }
    pthread_mutex_unlock(&rec->mutex);

    if (taken)
        free(m);
    return taken ? -EBUSY : 0;
}

void recorder_watchOvers(const uint32_t longest)
{
    if (rec == NULL)
        return;

    pthread_mutex_lock(&rec->mutex);
    if (longest == 0) {
        rec->overs.ready = false;
        rec->overs.clean = rec->overs.clean || (rec->overs.longest != 0);
    }
    rec->overs.longest = longest;
    pthread_mutex_unlock(&rec->mutex);
}

bool recorder_takeOver(struct recorderOver *over)
{
    if (rec == NULL)
        return false;

    pthread_mutex_lock(&rec->mutex);
    const bool ready = rec->overs.ready;
    if (ready)
        *over = rec->overs.done;
    rec->overs.ready = false;
    pthread_mutex_unlock(&rec->mutex);

    return ready;
}

void recorder_holdOver(void)
{
    if (rec == NULL)
        return;

    pthread_mutex_lock(&rec->mutex);
    rec->overs.slot = (rec->overs.slot + 1U) % OVER_SLOTS;
    pthread_mutex_unlock(&rec->mutex);
}
#endif

int recorder_send(const char *path)
{
    const int ret = requestSend(path);

    trace_event("rec send: %d", ret);
    return ret;
}

bool recorder_sending(void)
{
    // Read without the mutex: one byte, written by the recorder and UI
    return (rec != NULL) && rec->sending;
}

/*
 * With mutex held: all of the file was taken, or converted and taken.
 */
static bool sendOver(const struct send *sd)
{
    if (rec->pipe.ring != NULL)
        return rec->pipe.eof && (rec->pipe.count == 0);

    return sd->eof && (sd->count == 0);
}

/*
 * The next frame of the file, left in the ring: 0, -EAGAIN if the file is
 * not read that far yet, -ENODATA at its end.
 */
static int peekFile(uint8_t *frame, const size_t len)
{
    struct send *sd = &rec->send;
    int ret = 0;

    pthread_mutex_lock(&rec->mutex);
    if (!rec->sending || (len != sd->frameSize)) {
        ret = -ENODATA;
    } else if (sd->count == 0) {
        ret = sd->eof ? -ENODATA : -EAGAIN;
    } else {
        memcpy(frame, sd->ring + (sd->head * sd->frameSize), len);
        sd->lastTake = getTick();
    }
    pthread_mutex_unlock(&rec->mutex);

    return ret;
}

static void dropFile(void)
{
    struct send *sd = &rec->send;

    pthread_mutex_lock(&rec->mutex);
    if (sd->count > 0) {
        sd->head = (sd->head + 1) % sd->slots;
        sd->count--;
        if (sd->format != REC_FORMAT_ADPCM)
            countFrame(sd->rate);
    }
    pthread_mutex_unlock(&rec->mutex);
}

/*
 * The next converted frame or block, left in the ring, as peekFile(). The
 * codec starts at the first call: only now is the vocoder the OpMode's TX's.
 */
static int peekConverted(void *out, const size_t len)
{
    struct sendPipe *pp = &rec->pipe;
    int ret = 0;

    pthread_mutex_lock(&rec->mutex);
    pp->wanted = true;
    if (!rec->sending || (pp->ring == NULL) || (len != pp->unitSize)) {
        ret = -ENODATA;
    } else if (pp->count == 0) {
        ret = pp->eof ? -ENODATA : -EAGAIN;
    } else {
        memcpy(out, pp->ring + (pp->head * pp->unitSize), len);
        rec->send.lastTake = getTick();
    }
    pthread_mutex_unlock(&rec->mutex);

    return ret;
}

static void dropConverted(void)
{
    struct sendPipe *pp = &rec->pipe;

    pthread_mutex_lock(&rec->mutex);
    if (pp->count > 0) {
        pp->head = (pp->head + 1) % pp->slots;
        pp->count--;
    }
    pthread_mutex_unlock(&rec->mutex);
}

/*
 * Over now, so the OpMode does not key up again before the recorder thread
 * closes the file.
 */
static int sendResult(const int ret)
{
    if (ret == -ENODATA) {
        pthread_mutex_lock(&rec->mutex);
        rec->sending = false;
        pthread_mutex_unlock(&rec->mutex);
    }

    return ret;
}

int recorder_txPeek(uint8_t *frame, const size_t len)
{
    if (rec == NULL)
        return -ENODATA;

    // Set before sending is, and kept while it is
    return sendResult((rec->pipe.ring != NULL) ? peekConverted(frame, len) :
                                                 peekFile(frame, len));
}

/*
 * 160 samples of a 16 kHz file, to half as many at 8 kHz.
 */
static void decimateFrame(int16_t *wide, int16_t *out)
{
    // The send may end under the audio loop: its decimator goes under mutex
    pthread_mutex_lock(&rec->mutex);
    struct audioDecimator *dec = rec->send.dec;
    for (size_t i = 0; (dec != NULL) && (i < REC_FRAME_SAMPLES); i++) {
        if (audioDecimator_step(dec, &wide[i]))
            *out++ = wide[i];
    }
    pthread_mutex_unlock(&rec->mutex);
}

/*
 * The next file frame of a send, taken from the ring.
 */
static int takeSendFrame(uint8_t *frame, const size_t len)
{
    const int ret = peekFile(frame, len);

    if (ret == 0)
        dropFile();
    return ret;
}

/*
 * The next 160 samples of the WAV sent, as peekFile() returns. An
 * ADPCM block is no frame of 160 samples: it is decoded as a stream.
 */
static int sendSamples(const uint8_t format, int16_t *out)
{
    uint8_t *frame = rec->send.frame;
    const size_t len = recFile_frameSize(format);

    if (format != REC_FORMAT_ADPCM) {
        const int ret = takeSendFrame(frame, len);
        if (ret == 0)
            recFile_unpackWav(format, frame, REC_FRAME_SAMPLES, out);
        return ret;
    }

    struct imaAdpcm *dec = &rec->send.adpcm;
    if (rec->send.samplesLeft == 0) {
        if (rec->send.adpcmLoaded) {
            dropFile();
            rec->send.adpcmLoaded = false;
        }
        return -ENODATA;
    }

    size_t done = 0;
    while (done < REC_FRAME_SAMPLES) {
        if (imaAdpcm_blockEnd(dec)) {
            if (rec->send.adpcmLoaded) {
                dropFile();
                rec->send.adpcmLoaded = false;
            }
            const int ret = peekFile(frame, len);
            if ((ret < 0) && (done == 0))
                return ret;
            if (ret < 0) {
                memset(out + done, 0,
                       (REC_FRAME_SAMPLES - done) * sizeof(*out));
                break;
            }
            imaAdpcm_load(dec, frame);
            rec->send.adpcmLoaded = true;
        }
        size_t want = REC_FRAME_SAMPLES - done;
        if (want > rec->send.samplesLeft)
            want = rec->send.samplesLeft;
        const size_t decoded = imaAdpcm_decode(dec, out + done, want);
        done += decoded;
        rec->send.samplesLeft -= decoded;
        if (rec->send.samplesLeft == 0) {
            memset(out + done, 0,
                   (REC_FRAME_SAMPLES - done) * sizeof(*out));
            break;
        }
    }

    pthread_mutex_lock(&rec->mutex);
    countSamples(rec->send.rate, done);
    pthread_mutex_unlock(&rec->mutex);
    return 0;
}

/*
 * The next block at 8 kHz of the WAV sent: 0, or -ENODATA at its end. What
 * is not read yet is silence.
 */
static int fileBlock(int16_t *samples)
{
    int16_t *wide = rec->send.wide;
    // Set before sending is, and kept while it is. A block of 160 samples
    // at 8 kHz is one frame, or two of a 16 kHz file.
    const uint8_t format = rec->send.format;
    const bool isWide = (rec->send.rate == REC_RATE_16K);
    const size_t half = REC_FRAME_SAMPLES / 2;
    const size_t parts = isWide ? 2 : 1;

    for (size_t k = 0; k < parts; k++) {
        int16_t *dst = samples + (k * half);
        const int ret = sendSamples(format, isWide ? wide : samples);
        if ((ret == -EAGAIN) || ((ret < 0) && (k > 0))) {
            memset(dst, 0,
                   (REC_FRAME_SAMPLES - (k * half)) * sizeof(int16_t));
            return 0;
        }
        if (ret < 0)
            return ret;

        if (isWide)
            decimateFrame(wide, dst);
    }

    return 0;
}

#ifdef CONFIG_PARROT
/*
 * The next 160 samples of the Morse text, -ENODATA after the last element.
 */
static int morseBlock(int16_t *samples)
{
    int ret = 0;

    pthread_mutex_lock(&rec->mutex);
    struct morseSend *m = rec->morse;
    if (!rec->sending || (m == NULL) || (m->next == m->count))
        ret = -ENODATA;
    for (size_t i = 0; (ret == 0) && (i < REC_FRAME_SAMPLES); i++) {
        while ((m->left == 0) && (m->next < m->count)) {
            m->next++;
            if (m->next < m->count)
                m->left = m->pulse[m->next].duration_us / US_PER_SAMPLE;
        }
        const bool on = (m->next < m->count) && m->pulse[m->next].carrier_on;
        const float cosine = m->cosine * MORSE_COS - m->sine * MORSE_SIN;
        m->sine = m->sine * MORSE_COS + m->cosine * MORSE_SIN;
        m->cosine = cosine;
        samples[i] = on ? (int16_t)(m->sine * MORSE_LEVEL) : 0;
        if (m->left > 0)
            m->left--;
    }
    rec->send.lastTake = getTick();
    pthread_mutex_unlock(&rec->mutex);

    return ret;
}
#endif

bool recorder_fmTxSamples(int16_t *samples, size_t count)
{
    if ((rec == NULL) || (count != REC_FRAME_SAMPLES))
        return false;

#ifdef CONFIG_PARROT
    if (rec->morse != NULL)
        return sendResult(morseBlock(samples)) == 0;
#endif
    if (rec->pipe.ring == NULL)
        return sendResult(fileBlock(samples)) == 0;

    const size_t bytes = count * sizeof(*samples);
    const int ret = sendResult(peekConverted(samples, bytes));
    if (ret == 0)
        dropConverted();
    else
        memset(samples, 0, bytes);

    return ret != -ENODATA;
}

void recorder_txDrop(void)
{
    if (rec == NULL)
        return;

    if (rec->pipe.ring != NULL)
        dropConverted();
    else
        dropFile();
}

/*
 * The input of the codec, on its thread: a block of the WAV, once there is
 * enough of it for a whole one, or a frame of an encoded file.
 */
static int readPipe(void *in)
{
    struct send *sd = &rec->send;
    int ret = 0;

    if (recFile_isWav(sd->format)) {
        pthread_mutex_lock(&rec->mutex);
        const bool ready = sd->eof || (sd->count >= SEND_PIPE_AHEAD);
        pthread_mutex_unlock(&rec->mutex);
        ret = ready ? fileBlock(in) : -EAGAIN;
    } else {
        ret = takeSendFrame(in, sd->frameSize);
    }

    if (ret == -ENODATA) {
        pthread_mutex_lock(&rec->mutex);
        rec->pipe.eof = true;
        pthread_mutex_unlock(&rec->mutex);
    }

    return ret;
}

/*
 * The output of the codec, on its thread.
 */
static bool writePipe(const void *out)
{
    struct sendPipe *pp = &rec->pipe;

    pthread_mutex_lock(&rec->mutex);
    const bool room = pp->count < pp->slots;
    if (room) {
        const size_t slot = (pp->head + pp->count) % pp->slots;
        memcpy(pp->ring + (slot * pp->unitSize), out, pp->unitSize);
        pp->count++;
    }
    pthread_mutex_unlock(&rec->mutex);

    return room;
}

static const struct codecPipe encodePipe = {
    .read = readPipe,
    .write = writePipe,
    .decode = false,
};

static const struct codecPipe decodePipe = {
    .read = readPipe,
    .write = writePipe,
    .decode = true,
};

/*
 * With vocMutex held: the codec of the pipe, M17's or the DMR OpMode's, or
 * in FM one of our own.
 */
static bool startPipeCodec(const struct send *sd)
{
    struct sendPipe *pp = &rec->pipe;
    const bool fm = (rec->opMode == OPMODE_FM);
    const struct codecPipe *pipe = fm ? &decodePipe : &encodePipe;
    const uint8_t format = fm ? sd->format : REC_FORMAT_NONE;

    if ((rec->opMode == OPMODE_M17) || (format == REC_FORMAT_CODEC2)) {
        codec_init();
        if (codec_startPipe(pipe)) {
            pp->vocoder = VOC_CODEC2;
            return true;
        }
        codec_terminate();
        return false;
    }

#ifdef CONFIG_DMR
    if (fm && (dmrCodec_init(&ambe_ops) < 0))
        return false;
    pp->ownDmrInit = fm;
    if (dmrCodec_startPipe(pipe) == 0) {
        pp->vocoder = VOC_DMR;
        return true;
    }
    if (fm)
        dmrCodec_terminate();
    pp->ownDmrInit = false;
#endif

    return false;
}

/*
 * Start converting, once: a codec that does not start ends the send.
 */
static void startPipe(struct send *sd)
{
    bool ok = true;

    pthread_mutex_lock(&rec->vocMutex);
    if ((rec->pipe.vocoder == VOC_NONE) && !platform_getPttStatus()) {
        // What it recorded ended with the reception
        stopEncoder();
        ok = startPipeCodec(sd);
        trace_event("rec pipe: %d", (int)ok);
    }
    pthread_mutex_unlock(&rec->vocMutex);

    if (!ok)
        endSend();
}

/*
 * With vocMutex held.
 */
static void stopPipe(void)
{
    struct sendPipe *pp = &rec->pipe;

    if (pp->vocoder == VOC_CODEC2) {
        codec_stopPipe();
        codec_terminate();
    }
#ifdef CONFIG_DMR
    if (pp->vocoder == VOC_DMR) {
        dmrCodec_stopPipe();
        if (pp->ownDmrInit)
            dmrCodec_terminate();
    }
#endif

    pp->vocoder = VOC_NONE;
    pp->ownDmrInit = false;
}

static int requestPlay(const char *path)
{
    struct fsFile *file;
    struct recHeader hdr;

    if (rec == NULL)
        return -ENODEV;
    if (!fs_isMounted())
        return -ENODEV;
    if (strlen(path) >= REC_PATH_SIZE)
        return -ENAMETOOLONG;
    if (txWanted())
        return -EBUSY;

    int ret = openRecording(&file, path, &hdr);
    if (ret < 0)
        return ret;
    fs_close(file);

    if (vocoderFor(hdr.format, rec->opMode) == VOC_NONE)
        return -ENOTSUP;

    pthread_mutex_lock(&rec->mutex);
    if (rec->manual || rec->memo || rec->sending) {
        ret = -EBUSY;
    } else {
        snprintf(rec->playReq, sizeof(rec->playReq), "%s", path);
        rec->stopPlay = false;
        rec->paused = false;
    }
    pthread_mutex_unlock(&rec->mutex);

    return ret;
}

int recorder_play(const char *path)
{
    const int ret = requestPlay(path);

    trace_event("rec play: %d", ret);
    return ret;
}

void recorder_getStatus(struct recorderStatus *st)
{
    if (rec == NULL) {
        memset(st, 0, sizeof(*st));
        return;
    }

    pthread_mutex_lock(&rec->mutex);
    *st = rec->status;
    if (rec->full)
        st->flags |= RECORDER_FLAG_FULL;
    if (rec->paused)
        st->flags |= RECORDER_FLAG_PAUSED;
    if ((st->state == RECORDER_IDLE) && (rec->manual || rec->memo))
        st->state = RECORDER_RECORDING;
    pthread_mutex_unlock(&rec->mutex);
}

uint32_t recorder_changes(void)
{
    if (rec == NULL)
        return 0;

    pthread_mutex_lock(&rec->mutex);
    uint32_t n = rec->changes;
    pthread_mutex_unlock(&rec->mutex);

    return n;
}
