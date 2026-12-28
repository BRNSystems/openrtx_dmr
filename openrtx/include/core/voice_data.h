/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef VOICE_DATA_H
#define VOICE_DATA_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The clips of the voice prompts (docs/specs/voice-data.md), from the first
 * of these that holds valid data:
 *  - VOICE_DATA_PATH on the flash file system (CONFIG_VP_VOLUME);
 *  - on Linux, voiceprompts.vpc in the working directory;
 *  - the image in the firmware, unless it was built without one
 *    (CONFIG_VP_NO_IMAGE).
 * The data is open only while a prompt plays, so a file copied to the radio
 * is used from the next prompt on. Not reentrant: one thread (the UI) uses
 * it. Calls the file system: never from the rtx thread.
 */

#define VOICE_DATA_PATH "/voice/prompts.vpc" ///< The file on the volume.

/**
 * A clip of Codec2 3200 frames, 8 bytes each.
 */
struct voiceClip {
    uint32_t offset; ///< From the start of its file, bytes.
    uint32_t length; ///< Whole frames, bytes.
};

/**
 * Find the data and open it.
 *
 * @return 0 on success, also when it is open already, -ENODEV if there is no
 * valid data.
 */
int voiceData_open(void);

/**
 * Close the data. Safe when it is closed.
 */
void voiceData_close(void);

/**
 * Find the clip of a prompt.
 *
 * @param prompt: voice prompt ID.
 * @param clip: filled on success.
 * @return 0 on success, -ENOENT without such a prompt, -ENODEV if the data
 * is not open, -EIO for a read error.
 */
int voiceData_find(const uint16_t prompt, struct voiceClip *clip);

/**
 * Read clip data.
 *
 * @param offset: from the start of the data, bytes.
 * @param buf: destination.
 * @param len: bytes to read.
 * @return 0 on success, -ENODEV if the data is not open, -EIO for a read
 * error or past the end.
 */
int voiceData_read(const uint32_t offset, void *buf, const size_t len);

#ifdef __cplusplus
}
#endif

#endif // VOICE_DATA_H
