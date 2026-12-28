/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef VOICE_WORDS_H
#define VOICE_WORDS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Spoken words (CONFIG_VOICE_WORDS, docs/specs/read-aloud.md): one Codec2
 * 3200 clip per English word, in a file of the flash file system made on the
 * PC by `vpc_tool.py words`. The voice prompts read text aloud with them.
 * Not reentrant: one thread (the UI) uses it. Calls the file system: never
 * from the rtx thread.
 */

#define VOICE_WORDS_PATH "/voice/words.vpw" ///< The word file.
#define VOICE_WORDS_WORD_SIZE 20            ///< Most bytes of a word.

/**
 * Where the clip of a word is in the file.
 */
struct voiceWordClip {
    uint32_t offset; ///< From the start of the file, bytes.
    uint32_t length; ///< Whole 8-byte Codec2 frames, bytes.
};

/**
 * Open the word file and check its header. It stays open, which keeps the
 * volume mounted, until voiceWords_close().
 *
 * @return 0 on success, -EBUSY if already open, -ENODEV without a volume or
 * a word file, -EIO for a file that does not check.
 */
int voiceWords_open(void);

/**
 * Close the word file. Safe when it is closed.
 */
void voiceWords_close(void);

/**
 * Find the clip of a word.
 *
 * @param word: the word in any case, not NUL terminated.
 * @param len: its bytes.
 * @param clip: filled on success.
 * @return 0 on success, -ENOENT if the file does not have the word, -ENODEV
 * if it is not open, -EIO for a read error.
 */
int voiceWords_find(const char *word, const size_t len,
                    struct voiceWordClip *clip);

/**
 * Read clip data.
 *
 * @param offset: from the start of the file, bytes.
 * @param buf: destination.
 * @param len: bytes to read.
 * @return 0 on success, -ENODEV if the file is not open, -EIO for a read
 * error or past the end.
 */
int voiceWords_read(const uint32_t offset, void *buf, const size_t len);

#ifdef __cplusplus
}
#endif

#endif // VOICE_WORDS_H
