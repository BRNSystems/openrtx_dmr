/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CODEC2_STATE_H
#define CODEC2_STATE_H

#ifdef __cplusplus
extern "C" {
#endif

struct CODEC2;

/**
 * Create a Codec2 state for the 3200 bit/s mode, if there is memory for it.
 * codec2_create() does not check every allocation, and without its FFT tables
 * it recurses until the stack overflows. Free it with codec2_destroy().
 *
 * @return the state, or NULL without enough memory.
 */
struct CODEC2 *codec2State_create(void);

#ifdef __cplusplus
}
#endif

#endif // CODEC2_STATE_H
