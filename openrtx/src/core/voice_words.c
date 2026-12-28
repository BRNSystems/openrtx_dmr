/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/voice_words.h"
#include "core/crc.h"
#include "core/fs.h"
#include "core/utils.h"
#include <ctype.h>
#include <errno.h>
#include <stdbool.h>
#include <string.h>

#define WORDS_MAGIC 0x4457564FU ///< "OVWD", little endian.
#define WORDS_VERSION 1
#define FRAME_SIZE 8            ///< Bytes of a Codec2 3200 frame.

/**
 * Header of the word file, little endian as both kinds of target. The
 * records follow it, then the clips.
 */
struct wordsHeader {
    uint32_t magic;      ///< WORDS_MAGIC.
    uint16_t version;    ///< WORDS_VERSION.
    uint16_t recordSize; ///< sizeof(struct wordRecord).
    uint32_t count;      ///< Records, ascending by word.
    uint16_t crc;        ///< CRC-16/CCITT of the fields above.
    uint16_t reserved;   ///< 0.
};

struct wordRecord {
    uint32_t offset;                  ///< Of the clip, from the file's start.
    uint32_t length;                  ///< Of the clip, bytes.
    char word[VOICE_WORDS_WORD_SIZE]; ///< Lower case, padded with NULs.
};

BUILD_ASSERT(sizeof(struct wordsHeader) == 16, wordsHeaderSize);
BUILD_ASSERT(sizeof(struct wordRecord) == 28, wordRecordSize);

static struct fsFile *file;
static uint32_t wordCount;

static bool headerValid(const struct wordsHeader *header, const int fileSize)
{
    const size_t crcBytes = offsetof(struct wordsHeader, crc);

    if ((header->magic != WORDS_MAGIC) || (header->version != WORDS_VERSION)
        || (header->recordSize != sizeof(struct wordRecord))
        || (crc_ccitt(header, crcBytes) != header->crc)
        || (fileSize < (int)sizeof(*header)))
        return false;

    const uint32_t records = ((uint32_t)fileSize - sizeof(*header))
                           / sizeof(struct wordRecord);

    return header->count <= records;
}

int voiceWords_open(void)
{
    struct wordsHeader header;

    if (file != NULL)
        return -EBUSY;

    const int ret = fs_open(&file, VOICE_WORDS_PATH, FS_O_READ);
    if (ret < 0) {
        file = NULL;
        return (ret == -ENOENT) ? -ENODEV : ret;
    }

    if ((voiceWords_read(0, &header, sizeof(header)) < 0)
        || !headerValid(&header, fs_size(file))) {
        voiceWords_close();
        return -EIO;
    }

    wordCount = header.count;
    return 0;
}

void voiceWords_close(void)
{
    if (file != NULL)
        fs_close(file);

    file = NULL;
}

int voiceWords_read(const uint32_t offset, void *buf, const size_t len)
{
    if (file == NULL)
        return -ENODEV;

    if ((fs_seek(file, offset) < 0) || (fs_read(file, buf, len) != (int)len))
        return -EIO;

    return 0;
}

int voiceWords_find(const char *word, const size_t len,
                    struct voiceWordClip *clip)
{
    char key[VOICE_WORDS_WORD_SIZE] = { 0 };
    uint32_t low = 0;
    uint32_t high = wordCount;

    if (file == NULL)
        return -ENODEV;
    if (len > sizeof(key))
        return -ENOENT;

    for (size_t i = 0; i < len; i++)
        key[i] = (char)tolower((unsigned char)word[i]);

    while (low < high) {
        const uint32_t mid = low + ((high - low) / 2);
        struct wordRecord record;

        if (voiceWords_read(sizeof(struct wordsHeader) + (mid * sizeof(record)),
                            &record, sizeof(record))
            < 0)
            return -EIO;

        const int order = memcmp(record.word, key, sizeof(key));
        if (order == 0) {
            clip->offset = record.offset;
            clip->length = (record.length / FRAME_SIZE) * FRAME_SIZE;
            return 0;
        }

        if (order < 0)
            low = mid + 1;
        else
            high = mid;
    }

    return -ENOENT;
}
