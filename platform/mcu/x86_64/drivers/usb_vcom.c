/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#define _XOPEN_SOURCE 600
#define _DEFAULT_SOURCE

#include "drivers/usb_vcom.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <termios.h>
#include <unistd.h>

#define WRITE_TIMEOUT_MS 500

static int master = -1;
static int slave = -1; ///< Kept open: reads do not fail while no one is on

int vcom_init()
{
    struct termios tio;

    master = posix_openpt(O_RDWR | O_NOCTTY);
    if ((master < 0) || (grantpt(master) != 0) || (unlockpt(master) != 0))
        return -1;

    const char *name = ptsname(master);
    if (name == NULL)
        return -1;

    slave = open(name, O_RDWR | O_NOCTTY);
    if ((slave < 0) || (tcgetattr(slave, &tio) != 0))
        return -1;

    cfmakeraw(&tio);
    tcsetattr(slave, TCSANOW, &tio);
    fcntl(master, F_SETFL, fcntl(master, F_GETFL) | O_NONBLOCK);

    unlink(VCOM_LINK);
    if (symlink(name, VCOM_LINK) != 0)
        perror("Host link: symlink");

    printf("Host link on %s (%s)\n", name, VCOM_LINK);
    return 0;
}

ssize_t vcom_writeBlock(const void *buf, size_t len)
{
    const uint8_t *data = buf;
    size_t done = 0;
    int waited = 0;

    while (done < len) {
        ssize_t n = write(master, data + done, len - done);
        if (n > 0) {
            done += n;
            continue;
        }

        if ((n < 0) && (errno != EAGAIN))
            return -1;

        if (waited++ >= WRITE_TIMEOUT_MS) {
            // No reader: drop what the pseudo-terminal holds
            tcflush(slave, TCIFLUSH);
            return -1;
        }

        usleep(1000);
    }

    return len;
}

ssize_t vcom_readBlock(void *buf, size_t len)
{
    ssize_t n = read(master, buf, len);
    if ((n < 0) && (errno == EAGAIN))
        return 0;

    return n;
}
