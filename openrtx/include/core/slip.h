/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SLIP_H
#define SLIP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * SLIP framing, RFC 1055: frames on a byte stream, delimited by END, with END
 * and ESC in the data escaped.
 */

/**
 * Special bytes of SLIP.
 */
enum slipByte {
    SLIP_END = 0xC0,     ///< Frame delimiter.
    SLIP_ESC = 0xDB,     ///< Escape.
    SLIP_ESC_END = 0xDC, ///< END in the data, after ESC.
    SLIP_ESC_ESC = 0xDD, ///< ESC in the data, after ESC.
};

/**
 * Size of a frame of len bytes once encoded, in the worst case.
 */
#define SLIP_ENCODED_MAX(len) ((2 * (len)) + 2)

/**
 * Decoder state, for frames of up to size bytes.
 */
struct slipDecoder {
    uint8_t *buf;  ///< Frame being received.
    size_t size;   ///< Size of buf.
    size_t len;    ///< Bytes of the frame received so far.
    bool escaped;  ///< The previous byte was ESC.
    bool overflow; ///< The frame is longer than buf, dropped at END.
};

/**
 * Prepare a decoder.
 *
 * @param dec: decoder state.
 * @param buf: frame buffer, owned by the caller.
 * @param size: size of buf.
 */
void slip_initDecoder(struct slipDecoder *dec, uint8_t *buf, const size_t size);

/**
 * Feed one received byte.
 *
 * @param dec: decoder state.
 * @param byte: received byte.
 * @return the length of the frame completed by this byte, in dec->buf, or 0.
 * Empty and oversized frames are dropped.
 */
size_t slip_decode(struct slipDecoder *dec, const uint8_t byte);

/**
 * Encode one byte of a frame, escaped if needed.
 *
 * @param byte: frame byte.
 * @param out: destination, two bytes long.
 * @return the encoded length, 1 or 2.
 */
size_t slip_encodeByte(const uint8_t byte, uint8_t *out);

/**
 * Encode a frame, with an END before and after it.
 *
 * @param data: frame.
 * @param len: frame length.
 * @param out: destination, SLIP_ENCODED_MAX(len) bytes long.
 * @return the encoded length.
 */
size_t slip_encode(const uint8_t *data, const size_t len, uint8_t *out);

#ifdef __cplusplus
}
#endif

#endif // SLIP_H
