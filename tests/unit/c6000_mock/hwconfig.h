/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once
#include <cstddef>
#include <cstdint>

class HR_C6000
{
public:
    static constexpr size_t SYMBOL_HALF_BYTES = 36;
    static constexpr size_t FM_COPY_HALF_SAMPLES = 256;
    void startSymbolTx(const uint8_t *idle);
    void stopSymbolTx();
    void writeSymbols(uint8_t half, const uint8_t *data);
    void startFmCopy();
    void stopFmCopy();
    void readFmCopy(size_t index, uint8_t *data, size_t count);
    uint8_t sysInterrupts();
    void clearSysInterrupts(uint8_t flags);
};
extern HR_C6000 C6000;

struct FakeRcc {
    uint32_t APB2ENR;
};
struct FakeSyscfg {
    uint32_t EXTICR[4];
};
struct FakeExti {
    uint32_t RTSR, FTSR, PR, IMR;
};
extern FakeRcc *RCC;
extern FakeSyscfg *SYSCFG;
extern FakeExti *EXTI;

#define DMR_TS_INT 0
#define DMR_SYS_INT 1
#define RCC_APB2ENR_SYSCFGEN 1
#define SYSCFG_EXTICR1_EXTI0 0xF
#define SYSCFG_EXTICR1_EXTI0_PC 2
#define EXTI_RTSR_TR0 1
#define EXTI_FTSR_TR0 1
#define EXTI_PR_PR0 1
#define EXTI_IMR_MR0 1
#define EXTI_IMR_MR1 2
#define HR_C6000_REG82_FM_COPY 2
#define EXTI0_IRQn 0
inline void __DSB()
{
}
inline void NVIC_ClearPendingIRQ(int)
{
}
