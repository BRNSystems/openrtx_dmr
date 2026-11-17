/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/slip.h"

void slip_initDecoder(struct slipDecoder *dec, uint8_t *buf, const size_t size)
{
    dec->buf = buf;
    dec->size = size;
    dec->len = 0;
    dec->escaped = false;
    dec->overflow = false;
}

static void storeByte(struct slipDecoder *dec, const uint8_t byte)
{
    if (dec->len < dec->size)
        dec->buf[dec->len++] = byte;
    else
        dec->overflow = true;
}

size_t slip_decode(struct slipDecoder *dec, const uint8_t byte)
{
    size_t ret = 0;

    if (byte == SLIP_END) {
        if (dec->overflow == false)
            ret = dec->len;

        dec->len = 0;
        dec->escaped = false;
        dec->overflow = false;
    } else if (dec->escaped) {
        // An ESC followed by anything else is a protocol error: kept as is
        if (byte == SLIP_ESC_END)
            storeByte(dec, SLIP_END);
        else if (byte == SLIP_ESC_ESC)
            storeByte(dec, SLIP_ESC);
        else
            storeByte(dec, byte);

        dec->escaped = false;
    } else if (byte == SLIP_ESC) {
        dec->escaped = true;
    } else {
        storeByte(dec, byte);
    }

    return ret;
}

size_t slip_encodeByte(const uint8_t byte, uint8_t *out)
{
    if (byte == SLIP_END) {
        out[0] = SLIP_ESC;
        out[1] = SLIP_ESC_END;
        return 2;
    }

    if (byte == SLIP_ESC) {
        out[0] = SLIP_ESC;
        out[1] = SLIP_ESC_ESC;
        return 2;
    }

    out[0] = byte;
    return 1;
}

size_t slip_encode(const uint8_t *data, const size_t len, uint8_t *out)
{
    size_t n = 0;

    out[n++] = SLIP_END;
    for (size_t i = 0; i < len; i++)
        n += slip_encodeByte(data[i], out + n);

    out[n++] = SLIP_END;
    return n;
}
