/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: Apache-2.0 AND GPL-3.0-or-later
 *
 * OOK timing encoder ported from brnQuan/app/ooksender.c by Bruno Rybarsky.
 */

#ifndef OOK_H
#define OOK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define OOK_REMOTE_PROFILE_COUNT 4U
#define OOK_REMOTE_NAME_SIZE 16U
#define OOK_MAX_PULSES_PER_FRAME 132U

#ifdef __cplusplus
extern "C" {
#endif

enum ook_protocol
{
    OOK_PROTOCOL_PT2262 = 0,
    OOK_PROTOCOL_EV1527,
    OOK_PROTOCOL_RCSWITCH,
    OOK_PROTOCOL_INTERTECHNO,
    OOK_PROTOCOL_MANCHESTER,
    OOK_PROTOCOL_COUNT,
};

struct ook_pulse
{
    bool carrier_on;
    uint32_t duration_us;
};

/** Persistent fixed-code remote parameters; rolling-code systems are excluded. */
struct ook_remote_profile
{
    char name[OOK_REMOTE_NAME_SIZE];
    uint32_t code;
    uint32_t pulse_us;
    uint16_t repeats;
    uint8_t protocol;
    uint8_t argument;
    uint8_t extra;
    bool configured;
};

/**
 * Encode one or more OOK frames as alternating carrier levels and durations.
 *
 * `argument` is the trit count, key, bit count, or unit according to protocol;
 * `extra` is the rc-switch protocol number or Intertechno on/off bit.
 *
 * @param protocol: waveform format to encode.
 * @param code: protocol-specific address or data word.
 * @param argument: protocol-specific secondary field.
 * @param extra: protocol-specific optional field.
 * @param pulse_us: base timing unit, from 50 through 5000 microseconds.
 * @param repeats: number of complete frames to emit.
 * @param output: caller-owned pulse array.
 * @param capacity: number of elements available in output.
 * @param count: receives the number of pulses written, or zero on failure.
 * @return true on success.
 */
bool ook_encode(enum ook_protocol protocol, uint32_t code, uint8_t argument,
                uint8_t extra, uint32_t pulse_us, uint32_t repeats,
                struct ook_pulse *output, size_t capacity, size_t *count);

#ifdef __cplusplus
}
#endif

#endif // OOK_H