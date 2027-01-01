/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "interfaces/platform.h"
#include "core/memory_profiling.h"
#include "interfaces/delays.h"
#include "interfaces/audio.h"
#include "interfaces/radio.h"
#include "peripherals/gpio.h"
#include "hwconfig.h"
#include "core/threads.h"
#include "core/state.h"
#include "core/volume.h"
#include "drivers/tones/toneGenerator_MDx.h"
#include "stm32_pwm.h"
#include "stm32_adc.h"

#if defined(PLATFORM_MDUV3x0) || defined (PLATFORM_DM1701)
#include "drivers/baseband/HR_C6000.h"
#include "Cx000_dac.h"
#endif

#if defined(PLATFORM_MDUV3x0) && !defined(CONFIG_MCU_AUDIO_MOD)
#include "stm32_i2s.h"
#endif

#ifdef PLATFORM_MDUV3x0
#include "C6000_symtx.h"
#include "C6000_fmrx.h"
#endif

#ifdef CONFIG_STANDBY
static bool speakerInUse = false; // A path to the speaker is connected
static bool speakerMuted = false; // Silent, audio_muteSpeaker()
#endif


#define PATH(x,y) ((x << 4) | y)

static const uint8_t pathCompatibilityMatrix[9][9] =
{
    // MIC-SPK MIC-RTX MIC-MCU RTX-SPK RTX-RTX RTX-MCU MCU-SPK MCU-RTX MCU-MCU
    {    0   ,   0   ,   0   ,   1   ,   0   ,   1   ,   1   ,   0   ,   1   },  // MIC-RTX
    {    0   ,   0   ,   0   ,   0   ,   1   ,   1   ,   0   ,   0   ,   1   },  // MIC-SPK
    {    0   ,   0   ,   0   ,   1   ,   1   ,   0   ,   1   ,   1   ,   0   },  // MIC-MCU
    {    0   ,   1   ,   1   ,   0   ,   0   ,   0   ,   0   ,   1   ,   1   },  // RTX-SPK
    {    1   ,   0   ,   1   ,   0   ,   0   ,   0   ,   1   ,   0   ,   1   },  // RTX-RTX
    {    1   ,   1   ,   0   ,   0   ,   0   ,   0   ,   1   ,   1   ,   0   },  // RTX-MCU
    {    0   ,   1   ,   1   ,   0   ,   1   ,   1   ,   0   ,   0   ,   0   },  // MCU-SPK
    {    0   ,   0   ,   1   ,   1   ,   0   ,   1   ,   0   ,   0   ,   0   },  // MCU-RTX
    {    1   ,   1   ,   0   ,   1   ,   1   ,   0   ,   0   ,   0   ,   0   }   // MCU-MCU
};


static void stm32pwm_startCbk()
{
    toneGen_lockBeep();
    TIM3->CCER |= TIM_CCER_CC3E;
    TIM3->CR1  |= TIM_CR1_CEN;
}

static void stm32pwm_stopCbk()
{
    TIM3->CCER &= ~TIM_CCER_CC3E;
    toneGen_unlockBeep();
}

static const struct PwmChannelCfg stm32pwm_cfg =
{
    &(TIM3->CCR3),
    stm32pwm_startCbk,
    stm32pwm_stopCbk
};

#if defined(PLATFORM_MDUV3x0) || defined (PLATFORM_DM1701)
/*
 * The HR_C6000 DAC FIFO holds 32 samples, 4 ms at 8 kHz, and is refilled
 * only once empty. Polled every 4 ms, a poll landing just before the FIFO
 * runs out waited another 4 ms, and the clock drift between the two chips
 * made such gaps recur through the stream, distorting the audio. At 1 ms a
 * gap is at most 8 samples.
 */
static constexpr long long DAC_POLL_MS = 1;

/*
 * Apply a volume, 0 to 255, to the gains of the HR_C6000.
 */
static void applyVolume(const uint8_t volume)
{
#ifdef CONFIG_VOLUME_GAIN
    static uint8_t oldLine = 0;
    const bool lowReversed = state.settings.volumeLow != 0;
    const struct volumeGain gain = volume_gain(&state.settings, volume);
    const uint8_t line = gain.line << HR_C6000::CODEC_LINE_SHIFT;

    // What gets quieter first: no louder moment between the two
    if(line < oldLine)
        C6000.setCodecGain(HR_C6000::CODEC_LINE_GAIN, line);
    C6000.setDacGain(gain.dac, lowReversed);
    if(line > oldLine)
        C6000.setCodecGain(HR_C6000::CODEC_LINE_GAIN, line);
    oldLine = line;
#else
    // Map 0 - 255 range into -31 to 31
    C6000.setDacGain(((int8_t) (volume / 4)) - 32);
#endif
}

/*
 * Whether the volume or its settings changed since this said so last.
 */
static bool volumeChanged(const uint8_t volume)
{
    static uint8_t applied = 0xFF;
    static bool once = false;
#ifdef CONFIG_VOLUME_GAIN
    static uint8_t oldSettings = 0;
    const uint8_t now = state.settings.volumeFine
                      | (state.settings.volumeRange << 1)
                      | (state.settings.volumeLow << 3);
    const bool moved = volume_moved(applied, volume) || (now != oldSettings);

    oldSettings = now;
#else
    const bool moved = volume != applied;
#endif
    if(once && !moved)
        return false;

    once = true;
    applied = volume;
    return true;
}

static void *audio_thread(void *arg)
{
    memprof_registerThread("audio");
    (void) arg;

    unsigned long long now = getTick();

    Cx000dac_init(&C6000);

    while(state.devStatus != SHUTDOWN)
    {
        Cx000dac_task();
        #ifdef PLATFORM_MDUV3x0
        #ifdef CONFIG_HRC6000_SYMBOLS
        C6000symtx_task();
        #endif
        #ifdef CONFIG_HRC6000_FMCOPY
        C6000fmrx_task();
        #endif
        #endif

        // A beep may have its own volume, Cx000dac_setBeepVolume()
        const uint8_t volume = Cx000dac_volume(state.volume);
        if(volumeChanged(volume))
            applyVolume(volume);

        now += DAC_POLL_MS;
        sleepUntil(now);
    }

    Cx000dac_terminate();

    memprof_finishThread();
    return NULL;
}
#endif

const struct audioDevice outputDevices[] =
{
    {NULL,                    NULL,          0, SINK_MCU},
    #if defined(PLATFORM_MDUV3x0) || defined (PLATFORM_DM1701)
    {&Cx000_dac_audio_driver, NULL,          0, SINK_SPK},
    #else
    {&stm32_pwm_audio_driver, &stm32pwm_cfg, 0, SINK_SPK},
    #endif
    #if defined(CONFIG_HRC6000_SYMBOLS) && defined(PLATFORM_MDUV3x0)
    // Symbol streams through the HR_C6000, the others through the PWM
    {&C6000_symtx_audio_driver, &stm32pwm_cfg, 0, SINK_RTX},
    #else
    {&stm32_pwm_audio_driver, &stm32pwm_cfg, 0, SINK_RTX},
    #endif
};

const struct audioDevice inputDevices[] =
{
    {NULL,                    0,                 0,              SOURCE_MCU},
    #if defined(CONFIG_HRC6000_FMCOPY) && defined(PLATFORM_MDUV3x0)
    // 8 kHz streams from the HR_C6000 FM copy, the others from the I2S tap
    // where the radio has it, else from the ADC
    #ifdef CONFIG_RX_TAP_I2S
    {&C6000_fmrx_audio_driver, (const void *) STM32_I2S_RX_TAP, 0, SOURCE_RTX},
    #else
    {&C6000_fmrx_audio_driver, (const void *) 13, STM32_ADC_ADC2, SOURCE_RTX},
    #endif
    #elif defined(CONFIG_RX_TAP_I2S)
    // Unmodified MD-UV380: FM receive audio from the HR_C6000 over I2S
    {&stm32_i2s_audio_driver, (const void *) STM32_I2S_RX_TAP, 0, SOURCE_RTX},
    #else
    {&stm32_adc_audio_driver, (const void *) 13, STM32_ADC_ADC2, SOURCE_RTX},
    #endif
    #if defined(PLATFORM_MDUV3x0) && !defined(CONFIG_MCU_AUDIO_MOD)
    // Unmodified MD-UV380: the microphone reaches the MCU only over I2S
    {&stm32_i2s_audio_driver, (const void *) STM32_I2S_MIC, 0,  SOURCE_MIC},
    #else
    {&stm32_adc_audio_driver, (const void *) 3,  STM32_ADC_ADC2, SOURCE_MIC},
    #endif
};

void audio_init()
{
    gpio_setMode(AIN_MIC,  ANALOG);
    gpio_setMode(SPK_MUTE, OUTPUT);
    #ifndef PLATFORM_MD9600
    gpio_setMode(AIN_RTX,      ANALOG);
    gpio_setMode(AUDIO_AMP_EN, OUTPUT);
    #ifndef MDx_ENABLE_SWD
    gpio_setMode(MIC_PWR,      OUTPUT);
    #endif
    #endif

    gpio_setMode(BEEP_OUT, INPUT);

    gpio_setPin(SPK_MUTE);          // Speaker muted
    #ifndef PLATFORM_MD9600
    gpio_clearPin(AUDIO_AMP_EN);    // Audio PA off
    #ifndef MDx_ENABLE_SWD
    gpio_clearPin(MIC_PWR);         // Mic preamp. off
    #endif
    #endif

    stm32pwm_init();
    stm32adc_init(STM32_ADC_ADC2);

    #if defined(PLATFORM_MDUV3x0) || defined (PLATFORM_DM1701)
    gpio_setMode(DMR_CLK,  OUTPUT);
    gpio_setMode(DMR_MOSI, OUTPUT);
    gpio_setMode(DMR_MISO, INPUT);
    spi_init((const struct spiDevice *) &c6000_spi);
    C6000.init();

    pthread_attr_t attr;
    pthread_t      thread;
    struct sched_param param;

    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, AUDIO_THREAD_STKSIZE);

    param.sched_priority = THREAD_PRIO_RT;
    pthread_attr_setschedparam(&attr, &param);
    pthread_create(&thread, &attr, audio_thread, NULL);
    #endif
}

void audio_terminate()
{
    gpio_setPin(SPK_MUTE);          // Speaker muted
    #ifndef PLATFORM_MD9600
    gpio_clearPin(AUDIO_AMP_EN);    // Audio PA off
    #ifndef MDx_ENABLE_SWD
    gpio_clearPin(MIC_PWR);         // Mic preamp. off
    #endif
    #endif

    stm32pwm_terminate();
    stm32adc_terminate();
}

#ifdef CONFIG_STANDBY
void audio_muteSpeaker(const bool mute)
{
    speakerMuted = mute;

    if(mute)
        gpio_setPin(SPK_MUTE);
    else if(speakerInUse)
        gpio_clearPin(SPK_MUTE);
}
#endif

void audio_connect(const enum AudioSource source, const enum AudioSink sink)
{
    uint32_t path = PATH(source, sink);

    switch(path)
    {
        case PATH(SOURCE_MIC, SINK_SPK):
        case PATH(SOURCE_MIC, SINK_RTX):
        case PATH(SOURCE_MIC, SINK_MCU):
            #if !defined(PLATFORM_MD9600) && !defined(MDx_ENABLE_SWD)
            gpio_setPin(MIC_PWR);
            #endif
            break;

        case PATH(SOURCE_RTX, SINK_SPK):
            radio_enableAfOutput();
            break;

        // MD-UV380 uses HR_C6000 for MCU->SPK audio output. Switching between
        // incoming FM audio and DAC output is done automatically inside the IC.
        #if !defined(PLATFORM_MDUV3x0) && !defined(PLATFORM_DM1701)
        case PATH(SOURCE_MCU, SINK_SPK):
        #endif
        case PATH(SOURCE_MCU, SINK_RTX):
            gpio_setMode(BEEP_OUT, ALTERNATE | ALTERNATE_FUNC(2));
            break;

        default:
            break;
    }

    if(sink == SINK_SPK)
    {
        // Anti-pop: unmute speaker after 10ms from amp. power on
        #ifndef PLATFORM_MD9600
        gpio_setPin(AUDIO_AMP_EN);
        #endif
        sleepFor(0, 10);
        #ifdef CONFIG_STANDBY
        speakerInUse = true;
        if(speakerMuted)
            return;
        #endif
        gpio_clearPin(SPK_MUTE);
    }
}

void audio_disconnect(const enum AudioSource source, const enum AudioSink sink)
{
    uint32_t path = PATH(source, sink);

    if(sink == SINK_SPK)
    {
        #ifdef CONFIG_STANDBY
        speakerInUse = false;
        #endif
        gpio_setPin(SPK_MUTE);
        #ifndef PLATFORM_MD9600
        gpio_clearPin(AUDIO_AMP_EN);
        #endif
    }

    switch(path)
    {
        case PATH(SOURCE_MIC, SINK_SPK):
        case PATH(SOURCE_MIC, SINK_RTX):
        case PATH(SOURCE_MIC, SINK_MCU):
            #if !defined(PLATFORM_MD9600) && !defined(MDx_ENABLE_SWD)
            gpio_clearPin(MIC_PWR);
            #endif
            break;

        case PATH(SOURCE_RTX, SINK_SPK):
            radio_disableAfOutput();
            break;

        #if !defined(PLATFORM_MDUV3x0) && !defined(PLATFORM_DM1701)
        case PATH(SOURCE_MCU, SINK_SPK):
        #endif
        case PATH(SOURCE_MCU, SINK_RTX):
            gpio_setMode(BEEP_OUT, INPUT);  // Set output to Hi-Z
            break;

        default:
            break;
    }
}

bool audio_checkPathCompatibility(const enum AudioSource p1Source,
                                  const enum AudioSink   p1Sink,
                                  const enum AudioSource p2Source,
                                  const enum AudioSink   p2Sink)

{
    uint8_t p1Index = (p1Source * 3) + p1Sink;
    uint8_t p2Index = (p2Source * 3) + p2Sink;

#ifdef PLATFORM_MDUV3x0
    /*
     * RX audio to the speaker and to the MCU at once, for a data mode that
     * is also heard (SSTV): the speaker is the AF output enable, the MCU
     * input the discriminator ADC or the HR_C6000 I2S tap, two separate
     * signal paths. Radio check pending, docs/progress/m10-sstv-rx.md.
     */
    const bool rxSpeaker = (p1Source == SOURCE_RTX) && (p2Source == SOURCE_RTX)
                        && (((p1Sink == SINK_SPK) && (p2Sink == SINK_MCU))
                            || ((p1Sink == SINK_MCU) && (p2Sink == SINK_SPK)));
    if (rxSpeaker)
        return true;
#endif

    return pathCompatibilityMatrix[p1Index][p2Index] == 1;
}
