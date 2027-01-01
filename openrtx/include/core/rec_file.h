/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef REC_FILE_H
#define REC_FILE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Voice recording files: the header at the start of each file and the file
 * names, docs/specs/voice-recorder.md. Pure functions, no file system.
 */

#define REC_FILE_VERSION 1     ///< Version written in the header.
#define REC_HEADER_SIZE 48     ///< Bytes of a version 1 header.
#define REC_FRAME_MS 20        ///< Speech in one frame, at 8 kHz.
#define REC_CALLSIGN_SIZE 10   ///< Bytes of the callsign field.
#define REC_FRAME_MAX 320      ///< Bytes of the largest frame, PCM.
#define REC_FRAME_SAMPLES 160  ///< Samples of a PCM frame, at any rate.
#define REC_RATE_8K 8000       ///< Rate of Codec2, AMBE+2 and WAV files.
#define REC_RATE_16K 16000     ///< Rate of a wide band WAV file.
#define REC_HEADER_MAX 256     ///< Bytes read to find the frames.
#define REC_WAV_RIFF_OFS 4     ///< Offset of the RIFF size of a WAV.
#define REC_WAV_FACT_OFS 48    ///< Offset of the sample count, IMA ADPCM.
#define REC_DIR "/rec"         ///< Directory of the recordings.
#define REC_NAME_SIZE 32       ///< Bytes of a file name, NUL included.
#define REC_PATH_SIZE 40       ///< Bytes of a path in REC_DIR, NUL included.
#define REC_NAME_SUFFIX_MAX 99 ///< Last collision suffix tried.

/**
 * Frame formats.
 */
enum recFormat {
    REC_FORMAT_NONE = 0,   ///< Not a format.
    REC_FORMAT_CODEC2 = 1, ///< Codec2 3200, 8 bytes.
    REC_FORMAT_AMBE = 2,   ///< AMBE+2 DMR voice frame, 9 bytes.
    REC_FORMAT_PCM = 3,    ///< WAV, 16-bit PCM, 320 bytes.
    REC_FORMAT_ULAW = 4,   ///< WAV, G.711 mu-law, 160 bytes.
    REC_FORMAT_ADPCM = 5,  ///< WAV, IMA ADPCM, a block of 84 bytes.
};

/**
 * Flags of a recording.
 */
enum recFlag {
    REC_FLAG_RX = 0x01,     ///< Received audio.
    REC_FLAG_TX = 0x02,     ///< Own transmission.
    REC_FLAG_MIC = 0x04,    ///< Microphone memo.
    REC_FLAG_MANUAL = 0x08, ///< Started by the user, not auto record.
    REC_FLAG_OWN = 0x10,    ///< Received: a call to this radio alone.
    REC_FLAG_PRIVATE = 0x20, ///< Received: a private call, to whomever.
};

/**
 * Local time of the start of a recording, all 0 when not known.
 */
struct recTime {
    uint8_t year;   ///< Year - 2000.
    uint8_t month;  ///< 1 - 12.
    uint8_t day;    ///< 1 - 31.
    uint8_t hour;   ///< 0 - 23.
    uint8_t minute; ///< 0 - 59.
    uint8_t second; ///< 0 - 59.
};

/**
 * Content of a recording header.
 */
struct recHeader {
    uint32_t frequency;               ///< RX frequency, Hz.
    uint32_t srcId;                   ///< DMR source ID, 0 otherwise.
    uint32_t dstId;                   ///< DMR destination ID, 0 otherwise.
    struct recTime start;             ///< Start, local time.
    char callsign[REC_CALLSIGN_SIZE]; ///< M17, YSF source, NUL padded.
    uint32_t dataBytes;               ///< WAV data size, 0: to the end.
    uint32_t samples;                 ///< Valid ADPCM samples from fact.
    uint16_t headerSize;              ///< Bytes before the first frame.
    uint16_t rate;                    ///< Sample rate of a WAV, else 8000.
    uint8_t format;                   ///< enum recFormat.
    uint8_t mode;                     ///< enum opmode, 0 for a memo.
    uint8_t flags;                    ///< enum recFlag.
    bool hasSamples;                  ///< A fact sample count was present.
};

/**
 * Bytes of a frame of a format.
 *
 * @param format: enum recFormat.
 * @return the frame size, 0 for an unknown format.
 */
size_t recFile_frameSize(const uint8_t format);

/**
 * @param format: enum recFormat.
 * @return true for a WAV format.
 */
bool recFile_isWav(const uint8_t format);

/**
 * Write a header: the 48-byte header, or for a WAV format the RIFF header
 * with that header in an "orvr" chunk, its sizes for dataBytes of frames.
 *
 * @param hdr: the header; headerSize is ignored.
 * @param buf: REC_HEADER_MAX bytes.
 * @return bytes written, the offset of the first frame.
 */
size_t recFile_writeHeader(const struct recHeader *hdr, uint8_t *buf);

/**
 * The two sizes of a WAV header, for dataBytes of frames: the RIFF size,
 * at REC_WAV_RIFF_OFS, and the data size, at headerSize - 4.
 *
 * @param hdr: the header, its headerSize and dataBytes set.
 * @param riff: the RIFF size, 4 bytes little-endian.
 * @param data: the data size, 4 bytes little-endian.
 */
void recFile_wavSizes(const struct recHeader *hdr, uint8_t *riff,
                      uint8_t *data);

/**
 * The sample count of the fact chunk of a compressed WAV format, at
 * REC_WAV_FACT_OFS, for the number of valid samples.
 *
 * @param hdr: the header, its format and samples set.
 * @param fact: the count, 4 bytes little-endian.
 * @return false for a format without a fact chunk, fact untouched.
 */
bool recFile_wavFact(const struct recHeader *hdr, uint8_t *fact);

/**
 * Number of playable ADPCM samples, using fact when present.
 *
 * @param hdr: parsed ADPCM WAV header.
 * @return valid samples, or the full-block capacity when fact is absent.
 */
uint32_t recFile_adpcmSamples(const struct recHeader *hdr);

/**
 * Read a header: a recorder header, or a WAV file of 8 or 16 kHz mono
 * 16-bit PCM, mu-law or IMA ADPCM in blocks of 84 bytes, other rates and
 * block sizes refused (from the recorder, or from a PC: without "orvr"
 * chunk its fields are 0) whose samples start within REC_HEADER_MAX bytes.
 *
 * @param buf: the start of the file.
 * @param len: bytes in buf.
 * @param hdr: the header read.
 * @return 0, -EPROTONOSUPPORT for a WAV file of another sample rate or
 * ADPCM block size, or
 * -EINVAL if buf does not start with a header this firmware plays.
 */
int recFile_parseHeader(const uint8_t *buf, const size_t len,
                        struct recHeader *hdr);

/**
 * Number of whole frames of a recording.
 *
 * @param hdr: its header.
 * @param fileSize: bytes of the file.
 * @return the frame count.
 */
uint32_t recFile_frameCount(const struct recHeader *hdr,
                            const uint32_t fileSize);

/**
 * File name of a recording: "YYYY-MM-DD_HHMM_<mode>[_N].<ext>".
 *
 * @param hdr: its header: start, mode, flags and format.
 * @param suffix: 0 or 1 for none, 2 - REC_NAME_SUFFIX_MAX for "_N".
 * @param name: REC_NAME_SIZE bytes.
 */
void recFile_name(const struct recHeader *hdr, const uint8_t suffix,
                  char *name);

/**
 * Check whether a file name is one the recorder could have made: its
 * extension.
 *
 * @param name: the file name.
 * @return true for a ".c2", ".amb" or ".wav" name.
 */
bool recFile_isRecording(const char *name);

/**
 * @return the G.711 mu-law byte of a 16-bit sample.
 */
uint8_t recFile_ulawEncode(int16_t sample);

/**
 * @return the 16-bit sample of a G.711 mu-law byte.
 */
int16_t recFile_ulawDecode(uint8_t code);

/**
 * Pack 16-bit samples as a frame of a WAV format of one sample a byte or
 * two; IMA ADPCM frames come from core/ima_adpcm.h.
 *
 * @param format: REC_FORMAT_PCM (little-endian) or REC_FORMAT_ULAW.
 * @param samples: the samples.
 * @param count: their number.
 * @param frame: the frame, 2 * count bytes for PCM, count for mu-law.
 * @return the bytes written.
 */
size_t recFile_packWav(const uint8_t format, const int16_t *samples,
                       const size_t count, uint8_t *frame);

/**
 * Unpack a frame of PCM or mu-law into 16-bit samples.
 *
 * @param format: REC_FORMAT_PCM (little-endian) or REC_FORMAT_ULAW.
 * @param frame: the frame.
 * @param count: the samples it holds.
 * @param samples: the samples.
 */
void recFile_unpackWav(const uint8_t format, const uint8_t *frame,
                       const size_t count, int16_t *samples);

#ifdef __cplusplus
}
#endif

#endif // REC_FILE_H
