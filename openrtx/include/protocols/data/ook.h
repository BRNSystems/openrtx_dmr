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
#define OOK_PULSE_MIN_US 50U
#define OOK_PULSE_MAX_US 5000U
#define OOK_MAX_BITS 32U
#define OOK_PT2262_MAX_TRITS 12U
#define OOK_MAX_REPEATS 10U ///< Bound for stored profiles, sizes the TX buffer

#ifdef __cplusplus
extern "C" {
#endif

enum ook_protocol {
    OOK_PROTOCOL_PT2262 = 0,
    OOK_PROTOCOL_EV1527,
    OOK_PROTOCOL_RCSWITCH,
    OOK_PROTOCOL_INTERTECHNO,
    OOK_PROTOCOL_MANCHESTER,
    OOK_PROTOCOL_COUNT,
};

struct ook_pulse {
    bool carrier_on;
    uint32_t duration_us;
};

/**
 * Waveform of an rc-switch protocol: times in units of the pulse, the
 * carrier first, or last if inverted.
 */
struct ook_rc_protocol {
    uint16_t pulse_us; ///< Usual unit, us.
    uint8_t sync[2];   ///< Ends a frame.
    uint8_t zero[2];   ///< A bit 0.
    uint8_t one[2];    ///< A bit 1.
    bool inverted;     ///< The pause comes first.
};

/** Persistent fixed-code remote parameters; rolling-code systems are excluded. */
struct ook_remote_profile {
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
 * Check whether a set of parameters can be encoded. The fields are:
 *
 * - PT2262: code holds `argument` trits, two bits each, most significant
 *   first (0 = 0, 1 = 1, 2 = F); argument is the trit count, 1 to 12.
 * - EV1527: code is the 20-bit address, argument the 4-bit key.
 * - rc-switch: code is the data word, argument the bit count (1 to 32) and
 *   extra the rc-switch protocol number (1 to 7).
 * - Intertechno: code is the 26-bit address, argument the unit (0 to 15)
 *   and extra the on/off bit.
 * - Manchester: code is the data word, argument the bit count (1 to 32).
 *
 * @return true if ook_encode() accepts the parameters.
 */
bool ook_validate(enum ook_protocol protocol, uint32_t code, uint8_t argument,
                  uint8_t extra, uint32_t pulse_us, uint32_t repeats);

/**
 * Waveform of an rc-switch protocol.
 *
 * @param number: 1 to 7, as in the presets.
 * @return the waveform, NULL past the last.
 */
const struct ook_rc_protocol *ook_rcProtocol(uint8_t number);

/**
 * Format a PT2262 code as its trits, most significant first, F for 2.
 *
 * @param buf: output buffer.
 * @param size: size of buf, including the terminator.
 * @param code: trits packed two bits each.
 * @param count: number of trits in code.
 */
void ook_tritsToString(char *buf, size_t size, uint32_t code, uint8_t count);

/**
 * Parse a PT2262 code typed as one digit per trit, most significant first,
 * with 2 standing for F.
 *
 * @param text: NUL-terminated string of '0', '1' and '2'.
 * @param code: receives the trits packed two bits each.
 * @return the trit count, or 0 if text is empty, too long or not a trit string.
 */
uint8_t ook_parseTrits(const char *text, uint32_t *code);

/**
 * Encode one or more OOK frames as alternating carrier levels and durations.
 * See ook_validate() for the meaning of code, argument and extra.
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