/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#include "core/voice_data.h"
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#ifdef CONFIG_VP_VOLUME
#include "core/fs.h"
#endif

#define DATA_MAGIC 0x5056U   ///< "VP", little endian.
#define DATA_VERSION 0x1000U ///< v1000 OpenRTX.
#define TOC_SIZE 350         ///< Offsets in the table of contents.
#define CODEC2_HEADER_SIZE 7 ///< Of a .c2 file, at the start of each clip.
#define FRAME_SIZE 8         ///< Bytes of a Codec2 3200 frame.

struct dataHeader {
    uint32_t magic;
    uint32_t version;
};

#define CLIPS_START (sizeof(struct dataHeader) + (TOC_SIZE * sizeof(uint32_t)))

/**
 * Where the open data is.
 */
enum dataSource {
    SOURCE_NONE = 0,
    SOURCE_VOLUME, ///< File of the flash file system.
    SOURCE_STDIO,  ///< File of the PC.
    SOURCE_IMAGE,  ///< Linked into the firmware.
};

static enum dataSource source;

#ifdef CONFIG_VP_VOLUME
static struct fsFile *volumeFile;
#endif

#ifdef VP_USE_FILESYSTEM
static FILE *stdioFile;
#elif !defined(CONFIG_VP_NO_IMAGE)
extern unsigned char _vpdata_start;
extern unsigned char _vpdata_end;
unsigned char *vpData = &_vpdata_start;

static bool readImage(const uint32_t offset, void *buf, const size_t len)
{
    const uintptr_t start = (uintptr_t)vpData;
    const uintptr_t end = (uintptr_t)&_vpdata_end;

    if ((start > end) || (offset > (end - start))
        || ((end - start - offset) < len))
        return false;

    // The image is not guaranteed to be word-aligned
    memcpy(buf, vpData + offset, len);
    return true;
}
#endif

static bool openSource(const enum dataSource from)
{
    switch (from) {
#ifdef CONFIG_VP_VOLUME
        case SOURCE_VOLUME:
            return fs_open(&volumeFile, VOICE_DATA_PATH, FS_O_READ) == 0;
#endif
#ifdef VP_USE_FILESYSTEM
        case SOURCE_STDIO:
            stdioFile = fopen("voiceprompts.vpc", "rb");
            return stdioFile != NULL;
#elif !defined(CONFIG_VP_NO_IMAGE)
        case SOURCE_IMAGE:
            return true;
#endif
        default:
            return false;
    }
}

static bool dataValid(void)
{
    struct dataHeader header;
    uint32_t last;

    // The last offset is read to refuse a file cut within its table
    return (voiceData_read(0, &header, sizeof(header)) == 0)
        && (header.magic == DATA_MAGIC) && (header.version == DATA_VERSION)
        && (voiceData_read(CLIPS_START - sizeof(last), &last, sizeof(last))
            == 0);
}

int voiceData_open(void)
{
    if (source != SOURCE_NONE)
        return 0;

    for (int from = SOURCE_VOLUME; from <= SOURCE_IMAGE; from++) {
        if (!openSource((enum dataSource)from))
            continue;

        source = (enum dataSource)from;
        if (dataValid())
            return 0;

        voiceData_close();
    }

    return -ENODEV;
}

void voiceData_close(void)
{
#ifdef CONFIG_VP_VOLUME
    if (source == SOURCE_VOLUME)
        fs_close(volumeFile);
#endif
#ifdef VP_USE_FILESYSTEM
    if (source == SOURCE_STDIO)
        fclose(stdioFile);
#endif

    source = SOURCE_NONE;
}

int voiceData_read(const uint32_t offset, void *buf, const size_t len)
{
    bool done = false;

    switch (source) {
        case SOURCE_NONE:
            return -ENODEV;
#ifdef CONFIG_VP_VOLUME
        case SOURCE_VOLUME:
            done = (fs_seek(volumeFile, offset) == 0)
                && (fs_read(volumeFile, buf, len) == (int)len);
            break;
#endif
#ifdef VP_USE_FILESYSTEM
        case SOURCE_STDIO:
            done = (fseek(stdioFile, offset, SEEK_SET) == 0)
                && (fread(buf, len, 1, stdioFile) == 1);
            break;
#elif !defined(CONFIG_VP_NO_IMAGE)
        case SOURCE_IMAGE:
            done = readImage(offset, buf, len);
            break;
#endif
        default:
            break;
    }

    return done ? 0 : -EIO;
}

int voiceData_find(const uint16_t prompt, struct voiceClip *clip)
{
    uint32_t span[2]; // Of the prompt and of the next one, from CLIPS_START

    if (prompt >= (TOC_SIZE - 1))
        return -ENOENT;

    const int ret =
        voiceData_read(sizeof(struct dataHeader) + (prompt * sizeof(uint32_t)),
                       span, sizeof(span));
    if (ret < 0)
        return ret;
    if (span[1] < span[0])
        return -ENOENT;

    clip->offset = CLIPS_START + CODEC2_HEADER_SIZE + span[0];
    clip->length = ((span[1] - span[0]) / FRAME_SIZE) * FRAME_SIZE;
    return 0;
}
