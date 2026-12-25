/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "peripherals/watchdog.h"
#include "stm32f4xx.h"

/*
 * Independent watchdog (IWDG), clocked by the LSI: RM0090 (STM32F405/415,
 * STM32F407/417, STM32F427/437 and STM32F429/439 reference manual), chapter
 * "Independent watchdog (IWDG)", register IWDG_KR, IWDG_PR and IWDG_RLR:
 * https://www.st.com/resource/en/reference_manual/dm00031020.pdf
 */
enum iwdgKey {
    IWDG_KEY_RELOAD = 0xAAAA, ///< Reload the counter (IWDG_KR).
    IWDG_KEY_ACCESS = 0x5555, ///< Unlock IWDG_PR and IWDG_RLR (IWDG_KR).
    IWDG_KEY_START = 0xCCCC,  ///< Start the watchdog (IWDG_KR).
};

#define IWDG_PRESCALER_256 6U  ///< IWDG_PR, divide by 256 (IWDG_PR).
#define IWDG_RELOAD_MAX 0xFFFU ///< IWDG_RLR is 12 bits (IWDG_RLR).
#define LSI_HZ 32000U          ///< LSI, typical (STM32F405 datasheet).

void watchdog_start(const uint32_t timeoutMs)
{
    uint32_t reload = (timeoutMs * (LSI_HZ / 256U)) / 1000U;

    if (reload > IWDG_RELOAD_MAX)
        reload = IWDG_RELOAD_MAX;

    // Stopped while a debugger halts the core (RM0090, DBGMCU_APB1_FZ)
    DBGMCU->APB1FZ |= DBGMCU_APB1_FZ_DBG_IWDG_STOP;

    IWDG->KR = IWDG_KEY_ACCESS;
    IWDG->PR = IWDG_PRESCALER_256;
    IWDG->RLR = reload;
    IWDG->KR = IWDG_KEY_RELOAD;
    IWDG->KR = IWDG_KEY_START;
}

void watchdog_kick(void)
{
    IWDG->KR = IWDG_KEY_RELOAD;
}
