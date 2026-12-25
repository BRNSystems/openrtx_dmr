/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FILE_SINK_H
#define FILE_SINK_H

#include "interfaces/audio.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Driver writing an audio output stream to a file, raw 16 bit little endian,
 * at the pace of the stream's sample rate. The configuration parameter is
 * the file name with the full path; each stream starts the file anew.
 */
extern const struct audioDriver file_sink_audio_driver;

#ifdef __cplusplus
}
#endif

#endif // FILE_SINK_H
