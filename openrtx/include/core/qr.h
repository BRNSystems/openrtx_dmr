/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef QR_H
#define QR_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * QR codes, made from ISO/IEC 18004: byte mode, versions 1 to 6, which are
 * 21 to 41 modules wide.
 */

#define QR_VERSIONS 6
#define QR_TEXT_MAX 134  ///< Bytes in version 6 with the least correction.
#define QR_WORDS_MAX 172 ///< Codewords of version 6.
#define QR_SIZE_MAX (17 + (4 * QR_VERSIONS))
#define QR_QUIET 4       ///< Light modules a reader needs around the symbol.
#define QR_BITMAP ((((QR_SIZE_MAX) * (QR_SIZE_MAX)) + 7) / 8)

/**
 * Error correction, by the codewords that may be wrong.
 */
enum qrLevel {
    QR_LEVEL_L = 0, ///< 7 %.
    QR_LEVEL_M,     ///< 15 %.
    QR_LEVEL_Q,     ///< 25 %.
    QR_LEVEL_H,     ///< 30 %.
    QR_LEVELS,
};

/**
 * A symbol. About 600 bytes: for the heap.
 */
struct qrCode {
    uint8_t size;                ///< Modules in a row.
    uint8_t level;               ///< enum qrLevel.
    uint8_t mask;                ///< 0 to 7.
    uint8_t dark[QR_BITMAP];     ///< Modules, row by row.
    uint8_t fixed[QR_BITMAP];    ///< Those that hold no data.
    uint8_t words[QR_WORDS_MAX]; ///< Codewords in their order in the symbol.
};

/**
 * Make the symbol of a text: the smallest one, with the best correction that
 * fits it.
 *
 * @param qr: filled.
 * @param text: 1 to QR_TEXT_MAX bytes.
 * @return 0, or -EMSGSIZE.
 */
int qr_encode(struct qrCode *qr, const char *text);

/**
 * @param qr: the symbol.
 * @param x: column, from the left.
 * @param y: row, from the top.
 * @return true if the module is dark, false also outside.
 */
bool qr_isDark(const struct qrCode *qr, const int x, const int y);

#ifdef __cplusplus
}
#endif

#endif // QR_H
