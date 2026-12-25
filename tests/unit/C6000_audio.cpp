/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cerrno>
#include <chrono>
#include <future>
#include <memory>

#include "drivers/audio/C6000_fmrx.h"
#include "drivers/audio/C6000_symtx.h"
#include "hwconfig.h"
#include "interfaces/chip_modem.h"

static FakeRcc rcc;
static FakeSyscfg syscfg;
static FakeExti exti;
FakeRcc *RCC = &rcc;
FakeSyscfg *SYSCFG = &syscfg;
FakeExti *EXTI = &exti;
HR_C6000 C6000;

static uint32_t tick;
static uint8_t flags;
static unsigned int starts;
static unsigned int stops;
static bool paOn;
static uint8_t lastSymbols;

static void setPa(const bool on)
{
    paOn = on;
}

static void symbolInterrupt(const uint32_t now)
{
    tick = now;
    exti.PR = EXTI_PR_PR0;
    C6000symtx_task();
}

extern "C" long long getTick()
{
    return tick;
}

void gpio_setMode(int, int)
{
}
int gpio_readPin(int)
{
    return 0;
}
void HR_C6000::startSymbolTx(const uint8_t *)
{
}
void HR_C6000::stopSymbolTx()
{
}
void HR_C6000::writeSymbols(uint8_t, const uint8_t *symbols)
{
    lastSymbols = symbols[0];
}
void HR_C6000::startFmCopy()
{
    starts++;
}
void HR_C6000::stopFmCopy()
{
    stops++;
}
uint8_t HR_C6000::sysInterrupts()
{
    return flags;
}
void HR_C6000::clearSysInterrupts(uint8_t)
{
    flags = 0;
}
void HR_C6000::readFmCopy(size_t index, uint8_t *data, size_t count)
{
    for (size_t i = 0; i < count; i++) {
        uint16_t sample = static_cast<uint16_t>(index + i + 1);
        data[2 * i] = sample >> 8;
        data[(2 * i) + 1] = sample;
    }
}

static int adcStart(uint8_t, const void *, struct streamCtx *)
{
    return -EAGAIN;
}

static int i2sStart(uint8_t, const void *, struct streamCtx *)
{
    return -ENODEV;
}

static int pwmStart(uint8_t, const void *, struct streamCtx *)
{
    return -ENOSYS;
}

extern const struct audioDriver stm32_adc_audio_driver = {
    adcStart, nullptr, nullptr, nullptr, nullptr,
};
extern const struct audioDriver stm32_i2s_audio_driver = {
    i2sStart, nullptr, nullptr, nullptr, nullptr,
};
extern const struct audioDriver stm32_pwm_audio_driver = {
    pwmStart, nullptr, nullptr, nullptr, nullptr,
};

TEST_CASE("C6000 routers preserve other audio paths", "[c6000]")
{
    struct streamCtx ctx = {};
    ctx.sampleRate = 24000;
#ifdef CONFIG_RX_TAP_I2S
    REQUIRE(C6000_fmrx_audio_driver.start(0, nullptr, &ctx) == -ENODEV);
#else
    REQUIRE(C6000_fmrx_audio_driver.start(0, nullptr, &ctx) == -EAGAIN);
#endif
    REQUIRE(C6000_symtx_audio_driver.start(0, nullptr, &ctx) == -ENOSYS);
    ctx.sampleRate = 2400;
    ctx.bufMode = BUF_CIRC_DOUBLE;
    ctx.bufSize = 288;
    REQUIRE(C6000_symtx_audio_driver.start(0, nullptr, &ctx) == -ENOTSUP);
}

TEST_CASE("C6000 FM copy returns a complete linear buffer", "[c6000][fmrx]")
{
    std::array<stream_sample_t, 512> buffer = {};
    struct streamCtx ctx = {};
    ctx.buffer = buffer.data();
    ctx.bufSize = buffer.size();
    ctx.bufMode = BUF_LINEAR;
    ctx.sampleRate = 8000;
    exti = {};
    tick = 0;
    starts = stops = 0;

    REQUIRE(C6000_fmrx_audio_driver.start(0, nullptr, &ctx) == 0);
    flags = HR_C6000_REG82_FM_COPY;
    tick = 32;
    C6000fmrx_task();
    REQUIRE(ctx.running == 1);
    auto sync = std::async(std::launch::async, [&ctx] {
        return C6000_fmrx_audio_driver.sync(&ctx, 0);
    });
    bool waited = sync.wait_for(std::chrono::milliseconds(100))
               == std::future_status::timeout;
    flags = HR_C6000_REG82_FM_COPY;
    tick = 64;
    C6000fmrx_task();
    REQUIRE(ctx.running == 0);
    REQUIRE(sync.get() == 0);
    REQUIRE(waited);
    REQUIRE(buffer[0] == 1);
    REQUIRE(buffer[255] == 256);
    REQUIRE(buffer[256] == 257);
    REQUIRE(buffer[511] == 512);
    REQUIRE(starts == 1);
    REQUIRE(stops == 1);
}

TEST_CASE("C6000 FM linear completion remains available", "[c6000][fmrx]")
{
    std::array<stream_sample_t, 512> buffer = {};
    struct streamCtx ctx = {};
    ctx.buffer = buffer.data();
    ctx.bufSize = buffer.size();
    ctx.bufMode = BUF_LINEAR;
    ctx.sampleRate = 8000;
    exti = {};
    tick = 0;
    REQUIRE(C6000_fmrx_audio_driver.start(0, nullptr, &ctx) == 0);
    flags = HR_C6000_REG82_FM_COPY;
    tick = 32;
    C6000fmrx_task();
    flags = HR_C6000_REG82_FM_COPY;
    tick = 64;
    C6000fmrx_task();
    REQUIRE(C6000_fmrx_audio_driver.sync(&ctx, 0) == 0);
    REQUIRE(C6000_fmrx_audio_driver.sync(&ctx, 0) == -1);
}

TEST_CASE("C6000 FM copy restarts when unrelated interrupts persist",
          "[c6000][fmrx]")
{
    std::array<stream_sample_t, 512> buffer = {};
    struct streamCtx ctx = {};
    ctx.buffer = buffer.data();
    ctx.bufSize = buffer.size();
    ctx.bufMode = BUF_CIRC_DOUBLE;
    ctx.sampleRate = 8000;
    exti = {};
    tick = 0;
    starts = stops = 0;

    REQUIRE(C6000_fmrx_audio_driver.start(0, nullptr, &ctx) == 0);
    flags = 1;
    tick = 201;
    C6000fmrx_task();
    REQUIRE(starts == 2);
    REQUIRE(stops == 1);
    C6000_fmrx_audio_driver.terminate(&ctx);
}

TEST_CASE("C6000 FM copy stop waits past a stale sync point", "[c6000][fmrx]")
{
    std::array<stream_sample_t, 512> buffer = {};
    struct streamCtx ctx = {};
    ctx.buffer = buffer.data();
    ctx.bufSize = buffer.size();
    ctx.bufMode = BUF_CIRC_DOUBLE;
    ctx.sampleRate = 8000;
    exti = {};
    tick = 0;
    REQUIRE(C6000_fmrx_audio_driver.start(0, nullptr, &ctx) == 0);
    flags = HR_C6000_REG82_FM_COPY;
    tick = 32;
    C6000fmrx_task();
    C6000_fmrx_audio_driver.stop(&ctx);

    auto sync = std::async(std::launch::async, [&ctx] {
        return C6000_fmrx_audio_driver.sync(&ctx, 0);
    });
    bool waited = sync.wait_for(std::chrono::milliseconds(100))
               == std::future_status::timeout;
    flags = HR_C6000_REG82_FM_COPY;
    tick = 64;
    C6000fmrx_task();
    REQUIRE(sync.get() == -1);
    REQUIRE(waited);
}

TEST_CASE("C6000 symbol stop waits past a stale sync point", "[c6000][symtx]")
{
    std::array<stream_sample_t, 288> buffer = {};
    struct streamCtx ctx = {};
    ctx.buffer = buffer.data();
    ctx.bufSize = buffer.size();
    ctx.bufMode = BUF_CIRC_DOUBLE;
    ctx.sampleRate = 4800;
    exti = {};
    tick = 0;
    paOn = false;
    C6000symtx_setPaControl(setPa);

    ctx.bufSize++;
    REQUIRE(C6000_symtx_audio_driver.start(0, nullptr, &ctx) == -EINVAL);
    ctx.bufSize--;
    ctx.bufSize = 144;
    REQUIRE(C6000_symtx_audio_driver.start(0, nullptr, &ctx) == -EINVAL);
    ctx.bufSize = buffer.size();
    C6000symtx_setFormat(CHIP_DIBITS_GRAY, CHIP_IDLE_OUTER);
    REQUIRE(C6000_symtx_audio_driver.start(0, nullptr, &ctx) == 0);
    exti.PR = EXTI_PR_PR0;
    tick = 30;
    C6000symtx_task();
    exti.PR = EXTI_PR_PR0;
    tick = 60;
    C6000symtx_task();
    REQUIRE(paOn);
    REQUIRE(lastSymbols == 0x88);
    C6000_symtx_audio_driver.stop(&ctx);

    auto sync = std::async(std::launch::async, [&ctx] {
        return C6000_symtx_audio_driver.sync(&ctx, 0);
    });
    bool waited = sync.wait_for(std::chrono::milliseconds(100))
               == std::future_status::timeout;
    symbolInterrupt(90);
    symbolInterrupt(120);
    symbolInterrupt(150);
    symbolInterrupt(180);
    REQUIRE(sync.get() == 0);
    REQUIRE(waited);
    REQUIRE_FALSE(paOn);
    C6000symtx_setFormat(CHIP_DIBITS_ETSI, CHIP_IDLE_ALTERNATE);
    C6000_symtx_audio_driver.terminate(&ctx);
    exti.PR = EXTI_PR_PR0;
    C6000symtx_task();
}

TEST_CASE("C6000 symbol stop wakes after a buffer underrun", "[c6000][symtx]")
{
    std::array<stream_sample_t, 288> buffer = {};
    struct streamCtx ctx = {};
    ctx.buffer = buffer.data();
    ctx.bufSize = buffer.size();
    ctx.bufMode = BUF_CIRC_DOUBLE;
    ctx.sampleRate = 4800;
    exti = {};
    tick = 0;
    paOn = false;
    C6000symtx_setPaControl(setPa);
    REQUIRE(C6000_symtx_audio_driver.start(0, nullptr, &ctx) == 0);
    symbolInterrupt(30);
    symbolInterrupt(60);
    symbolInterrupt(90);

    C6000_symtx_audio_driver.stop(&ctx);
    auto sync = std::async(std::launch::async, [&ctx] {
        return C6000_symtx_audio_driver.sync(&ctx, 0);
    });
    bool waited = sync.wait_for(std::chrono::milliseconds(100))
               == std::future_status::timeout;
    symbolInterrupt(120);
    symbolInterrupt(150);
    symbolInterrupt(180);
    bool ended = sync.wait_for(std::chrono::milliseconds(100))
              == std::future_status::ready;
    if (!ended)
        C6000_symtx_audio_driver.terminate(&ctx);
    REQUIRE(sync.get() == 0);
    REQUIRE(ended);
    REQUIRE(waited);
    REQUIRE_FALSE(paOn);
    C6000_symtx_audio_driver.terminate(&ctx);
    exti.PR = EXTI_PR_PR0;
    C6000symtx_task();
}

TEST_CASE("C6000 symbol terminate releases the stream context",
          "[c6000][symtx]")
{
    std::array<stream_sample_t, 288> buffer = {};
    auto ctx = std::make_unique<struct streamCtx>();
    ctx->buffer = buffer.data();
    ctx->bufSize = buffer.size();
    ctx->bufMode = BUF_CIRC_DOUBLE;
    ctx->sampleRate = 4800;
    exti = {};
    tick = 0;
    paOn = false;
    C6000symtx_setPaControl(setPa);
    REQUIRE(C6000_symtx_audio_driver.start(0, nullptr, ctx.get()) == 0);
    C6000_symtx_audio_driver.terminate(ctx.get());
    ctx.reset();
    exti.PR = EXTI_PR_PR0;
    C6000symtx_task();
}
