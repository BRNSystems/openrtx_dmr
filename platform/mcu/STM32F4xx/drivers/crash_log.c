/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "crash_log.h"
#include "core/utils.h"
#include "stm32f4xx.h"
#include <stdint.h>
#include <string.h>

#define RECORD_MAGIC 0x43524153U ///< "CRAS"
#define TEXT_MAX 240

struct crashRecord {
    uint32_t magic;
    uint32_t len;
    char text[TEXT_MAX];
};

/*
 * Reset flags of RCC_CSR (RM0090, section 7.3.21), in the order they are
 * reported.
 */
static const struct {
    uint32_t mask;
    const char *name;
} resetFlags[] = {
    { RCC_CSR_BORRSTF, "brown-out" },
    { RCC_CSR_PINRSTF, "pin" },
    { RCC_CSR_PORRSTF, "power-on" },
    { RCC_CSR_SFTRSTF, "software" },
    { RCC_CSR_IWDGRSTF, "independent watchdog" },
    { RCC_CSR_WWDGRSTF, "window watchdog" },
    { RCC_CSR_LPWRRSTF, "low power" },
};

static struct crashRecord record __attribute__((section(".noinit")));
static char previous[TEXT_MAX + 1];
static uint32_t resetCause;

void crashLog_init(void)
{
    if ((record.magic == RECORD_MAGIC) && (record.len <= TEXT_MAX)) {
        memcpy(previous, record.text, record.len);
        previous[record.len] = '\0';
    }

    record.magic = 0;
    record.len = 0;

    resetCause = RCC->CSR;
    RCC->CSR |= RCC_CSR_RMVF;
}

/*
 * The kernel's error text (kernel/logging.h), with interrupts disabled: it
 * reboots right after.
 */
void IRQerrorLogHook(const char *string)
{
    if (record.magic != RECORD_MAGIC) {
        record.magic = RECORD_MAGIC;
        record.len = 0;
    }

    size_t n = strnlen(string, TEXT_MAX - record.len);
    memcpy(record.text + record.len, string, n);
    record.len += n;
}

/*
 * Append text to buf, of size len holding n characters, keeping it null
 * terminated; return the new n.
 */
static size_t append(char *buf, const size_t len, size_t n, const char *text)
{
    size_t room = len - 1 - n;
    size_t add = strnlen(text, room);

    memcpy(buf + n, text, add);
    n += add;
    buf[n] = '\0';

    return n;
}

size_t crashLog_report(char *buf, size_t len)
{
    size_t n = append(buf, len, 0, "reset:");

    for (size_t i = 0; i < ARRAY_SIZE(resetFlags); i++) {
        if (resetCause & resetFlags[i].mask) {
            n = append(buf, len, n, " ");
            n = append(buf, len, n, resetFlags[i].name);
        }
    }

    n = append(buf, len, n, "\n");
    if (previous[0] != '\0')
        return append(buf, len, n, previous);

    return append(buf, len, n, "no error recorded");
}
