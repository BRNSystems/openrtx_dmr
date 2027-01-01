/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "interfaces/delays.h"
#include "interfaces/nvmem.h"
#include "interfaces/radio.h"
#include "peripherals/gpio.h"
#include "calibration/calibInfo_MDx.h"
#include "hwconfig.h"
#include <algorithm>
#include "core/freq_trim.h"
#include "core/utils.h"
#include "core/tx_power.h"
#include "core/tone_tail.h"
#include "radioUtils.h"
#include "drivers/baseband/HR_C6000.h"
#include "drivers/baseband/AT1846S.h"
#include "core/dcs.h"
#ifdef CONFIG_OOK
#include "core/nvmem_device.h"
#include <errno.h>
#endif
#ifdef CONFIG_DEVIATION_SETTINGS
#include "core/settings.h"
#endif
#ifdef CONFIG_CHIP_MODEM
#include "drivers/audio/C6000_fmrx.h"
#include "drivers/audio/C6000_slots.hpp"
#include "drivers/audio/C6000_symtx.h"
#include "interfaces/chip_modem.h"
#include <errno.h>
#include <pthread.h>
#include <string.h>
#endif


static const rtxStatus_t *config;                // Pointer to data structure with radio configuration

static mduv3x0Calib_t calData;                   // Calibration data
static Band    currRxBand = BND_NONE;            // Current band for RX
static Band    currTxBand = BND_NONE;            // Current band for TX
static uint8_t txpwr_very_lo = 0;
static uint8_t txpwr_lo   = 0;                   // APC voltage for TX output power control, low power
static uint8_t txpwr_mid  = 0;                   // APC voltage for TX output power control, mid power
static uint8_t txpwr_hi   = 0;                   // APC voltage for TX output power control, high power
static uint8_t rxModBias  = 0;                   // VCXO bias for RX
static uint8_t txModBias  = 0;                   // VCXO bias for TX
static uint16_t probeTone = 0;                   // Tone search CTCSS, 0 none
static uint16_t probeDcs = 0;                    // Tone search DCS code, 0 none
static bool     probeDcsInv = false;             // Its polarity is inverted

static enum opstatus radioStatus;                // Current operating status

#if defined(CONFIG_OOK) || defined(CONFIG_CW)
static const struct ook_pulse *ookPulses;
static volatile size_t ookPulseCount;
static volatile size_t ookPulseIndex;
static volatile bool ookRunning;

/*
 * Pulse modes key TX_PA_EN and RF_APC_SW together by default. With PA hold
 * enabled, TX_PA_EN is raised by radio_enableTx() and held until
 * radio_disableRtx(), and only RF_APC_SW is keyed: the PA load on the VCO then
 * stays constant and the carrier does not drift on every keying edge.
 * Latched when TX starts, so a configuration change cannot alter it mid-TX.
 */
static volatile bool ookHoldPa;

/*
 * After the AT1846S enters TX the carrier starts up to 4 kHz high and
 * settles in about 60 ms (measured with an SDR at 433.5 MHz on the Plus);
 * later key-downs stay within 50 Hz. The first pulse waits until this long
 * after radio_enableTx(), the carrier kept off meanwhile.
 */
static constexpr long long OOK_SETTLE_MS = 100;
static long long ookTxStart;            ///< Tick of the last radio_enableTx().
static volatile bool ookLeadIn;         ///< Timer runs the settle, not pulse 0.

static void ookSetCarrier(const bool on)
{
    if (on) {
        if (!ookHoldPa)
            gpio_setPin(TX_PA_EN);
        gpio_setPin(RF_APC_SW);
    } else {
        gpio_clearPin(RF_APC_SW);
        if (!ookHoldPa)
            gpio_clearPin(TX_PA_EN);
    }
}

static void ookStopTimer()
{
    TIM5->CR1 = 0U;
    TIM5->DIER = 0U;
    TIM5->SR = 0U;
    ookSetCarrier(false);
    ookRunning = false;
}

void TIM5_IRQHandler()
{
    if ((TIM5->SR & TIM_SR_UIF) == 0U)
        return;

    TIM5->SR = 0U;
    if (ookLeadIn)
        ookLeadIn = false;
    else
        ookPulseIndex++;
    if (ookPulseIndex >= ookPulseCount) {
        ookStopTimer();
        return;
    }

    const struct ook_pulse *pulse = &ookPulses[ookPulseIndex];
    ookSetCarrier(pulse->carrier_on);

    TIM5->CNT = 0U;
    TIM5->ARR = pulse->duration_us - 1U;
    TIM5->EGR = TIM_EGR_UG;
    TIM5->SR = 0U;
    TIM5->CR1 = TIM_CR1_CEN;
}

int radio_ookTransmit(const struct ook_pulse *pulses, const size_t count)
{
    if ((pulses == NULL) || (count == 0U) || (config->txDisable != 0U) ||
        (radioStatus != TX) ||
        ((config->opMode != OPMODE_OOK) &&
         ((config->opMode != OPMODE_CW) || !config->cwCarrierKeying)))
        return -EINVAL;

    ookStopTimer();
    ookPulses = pulses;
    ookPulseCount = count;
    ookPulseIndex = 0U;

    const long long settled = ookTxStart + OOK_SETTLE_MS;
    const long long now = getTick();
    ookLeadIn = now < settled;
    const uint32_t firstUs = ookLeadIn
                           ? static_cast<uint32_t>(settled - now) * 1000U
                           : pulses[0].duration_us;

    RCC->APB1ENR |= RCC_APB1ENR_TIM5EN;
    TIM5->CR1 = 0U;
    TIM5->PSC = 83U;
    TIM5->ARR = firstUs - 1U;
    TIM5->CNT = 0U;
    TIM5->DIER = TIM_DIER_UIE;
    TIM5->EGR = TIM_EGR_UG;
    TIM5->SR = 0U;
    NVIC_SetPriority(TIM5_IRQn, 2U);
    NVIC_ClearPendingIRQ(TIM5_IRQn);
    NVIC_EnableIRQ(TIM5_IRQn);

    if (!ookLeadIn && pulses[0].carrier_on)
        ookSetCarrier(true);

    ookRunning = true;
    TIM5->CR1 = TIM_CR1_CEN;
    return 0;
}

bool radio_ookActive()
{
    return ookRunning;
}
#endif

HR_C6000 C6000((const struct spiDevice *) &c6000_spi, { DMR_CS }); // HR_C6000 driver
static AT1846S& at1846s = AT1846S::instance();   // AT1846S driver

/* Fractional APC interpolation factors from GDCKO calibration/trx code. */
static constexpr float VERY_LOW_FACTOR_VHF = 0.63f;
static constexpr float VERY_LOW_FACTOR_UHF = 0.72f;
static constexpr float LOW_500_FACTOR_VHF = 0.35f;
static constexpr float LOW_500_FACTOR_UHF = 0.40f;
static constexpr float LOW_750_FACTOR_VHF = 0.70f;
static constexpr float LOW_750_FACTOR_UHF = 0.70f;
static constexpr float MID_SCALE_VHF = 1.00f;
static constexpr float MID_SCALE_UHF = 1.05f;
static constexpr float HIGH_SCALE_VHF = 1.10f;
static constexpr float HIGH_SCALE_UHF = 1.25f;

/*
 * In the AT1846S configuration used for DMR the MD-UV380 transmits about
 * 3 kHz low at 12.5 kHz bandwidth. OpenGD77 (MDUV380 release 20260130,
 * hardware/radioHardwareInterface.c, radioSetFrequency()) corrects it by the
 * same amount; the POCSAG shift is the 25 kHz equivalent. Both are
 * settings now (config->dmrTxShift, pocsagTxShift), with these values as
 * defaults (CONFIG_DMR_TX_SHIFT_HZ, CONFIG_POCSAG_TX_SHIFT_HZ in hwconfig.h).
 */
static constexpr float MID_3W_FACTOR_VHF = 0.34f;
static constexpr float MID_3W_FACTOR_UHF = 0.25f;
static constexpr float MID_4W_FACTOR_VHF = 0.61f;
static constexpr float MID_4W_FACTOR_UHF = 0.55f;

#ifdef PLATFORM_MDUV3x0P
static constexpr float PLUS_LOW_SCALE_VHF = 0.65f;
static constexpr float PLUS_LOW_SCALE_UHF = 0.70f;
static constexpr float PLUS_MID_SCALE_VHF = 1.25f;
static constexpr float PLUS_MID_SCALE_UHF = 1.20f;
static constexpr float PLUS_HIGH_SCALE_VHF = 1.40f;
static constexpr float PLUS_HIGH_SCALE_UHF = 1.35f;
static constexpr float PLUS_LOW_500_VHF = 0.58f;
static constexpr float PLUS_LOW_500_UHF = 0.55f;
static constexpr float PLUS_LOW_750_VHF = 0.83f;
static constexpr float PLUS_LOW_750_UHF = 0.75f;
static constexpr float PLUS_MID_2W_VHF = 0.21f;
static constexpr float PLUS_MID_2W_UHF = 0.17f;
static constexpr float PLUS_MID_3W_VHF = 0.45f;
static constexpr float PLUS_MID_3W_UHF = 0.43f;
#endif

/*
 * Level of M17 and System Fusion from the MCU, found experimentally. On a
 * MD-UV390 Plus measured with an SDR at 433.5 MHz: with +6 dB the deviation
 * was 7 dB low, with +12 dB 3.6 dB low; the mod1 amplitude (Q) makes up for
 * the rest: M17 then has 2.40 of 2.40 kHz, System Fusion 2.74 of 2.70 kHz.
 * Mod2 (I) has no effect on this path. From +15 dB on it clips.
 */
#ifdef PLATFORM_MDUV3x0P
static constexpr int8_t MCU_4FSK_GAIN_DB = 12;
static constexpr uint8_t MCU_4FSK_Q_PERCENT = 150;
#else
static constexpr int8_t MCU_4FSK_GAIN_DB = 6;
static constexpr uint8_t MCU_4FSK_Q_PERCENT = 100;
#endif

/*
 * Level of the modes that send tones from the MCU: APRS, RTTY, CW, Hell, DTMF
 * and SSTV. On a MD-UV390 Plus at 433.5 MHz APRS had 0.85 kHz of deviation
 * with +6 dB and the calibrated Q (SDR, 2026-12-31).
 */
#ifdef PLATFORM_MDUV3x0P
static constexpr int8_t MCU_TONE_GAIN_DB = 12;
static constexpr uint8_t MCU_TONE_Q_PERCENT_25K = 175;
static constexpr uint8_t MCU_TONE_Q_PERCENT_12K5 = 125;
#else
static constexpr int8_t MCU_TONE_GAIN_DB = 6;
static constexpr uint8_t MCU_TONE_Q_PERCENT_25K = 100;
static constexpr uint8_t MCU_TONE_Q_PERCENT_12K5 = 100;
#endif

static constexpr int8_t BASEBAND_GAIN_DB = 6; ///< Two level FSK of the MCU.

static constexpr uint16_t DAC_MAX = 4095U;   // 12-bit APC DAC
static constexpr uint8_t DAC_SHIFT = 4U;     // Left-aligned DAC register

/*
 * Tune the AT1846S, corrected for the error of the reference oscillator.
 */
static void setTrimmedFrequency(const freq_t freq)
{
#ifdef CONFIG_FREQ_TRIM
    at1846s.setFrequency(freqTrim_apply(freq, config->freqTrim));
#else
    at1846s.setFrequency(freq);
#endif
}

static bool toneTurned; ///< The tail has turned the CTCSS tone around.

/*
 * Send the channel's TX CTCSS tone or DCS code.
 */
static void enableTxTone()
{
    if (config->txToneType == TONE_CTCSS)
        at1846s.enableTxCtcss(config->txTone);
    else
        at1846s.enableTxCdcss(dcs_word(config->txTone),
                              config->txToneType == TONE_DCS_INV);
}

/*
 * Modes whose signal is a tone made by the MCU.
 */
static bool isToneMode(const uint8_t mode)
{
    return (mode == OPMODE_RTTY) || (mode == OPMODE_APRS)
        || (mode == OPMODE_CW) || (mode == OPMODE_SSTV);
}

/*
 * Whether the MCU sends two level FSK, which needs a response flat to 0 Hz.
 */
static bool isBaseband()
{
    return (config->opMode == OPMODE_POCSAG)
        || ((config->opMode == OPMODE_APRS) && config->aprs4800);
}

/*
 * A modulation amplitude scaled to a percentage of it.
 */
static uint8_t scaleQ(const uint8_t q, const uint8_t percent)
{
    const uint32_t scaled = (uint32_t)q * percent / 100U;

    return (scaled > UINT8_MAX) ? UINT8_MAX : static_cast<uint8_t>(scaled);
}

#ifdef CONFIG_ANALOG_TX_SHIFT_HZ
/*
 * Modes sent through the HR_C6000 analog TX path other than FM: on the Plus
 * their carrier is 6.0 to 6.5 kHz below the FM one, measured with an SDR at
 * 433.5 MHz for CW (audio and carrier keying), DTMF and SSTV, and at
 * 169.4375 MHz for CW, APRS, POCSAG, RTTY, DTMF and Hell; the same with
 * any audio input, either Q calibration table, the AT1846S in FM or DMR mode
 * and with pre-emphasis. POCSAG has its own setting, pocsag_tx_shift.
 */
static bool analogTxShifted(const uint8_t mode)
{
    switch (mode) {
        case OPMODE_RTTY:
#ifdef CONFIG_APRS
        case OPMODE_APRS:
#endif
#ifdef CONFIG_OOK
        case OPMODE_OOK:
#endif
#ifdef CONFIG_CW
        case OPMODE_CW:
#endif
#ifdef CONFIG_SSTV
        case OPMODE_SSTV:
#endif
            return true;

        default:
            return false;
    }
}
#endif

static uint8_t clampApc(const float value)
{
    return static_cast<uint8_t>(std::max(0.0f, std::min(value, 255.0f)));
}

static uint8_t scaleApc(const uint8_t value, const float factor)
{
    return clampApc(static_cast<float>(value) * factor);
}

static float interpolateApc(const uint8_t lower, const uint8_t upper,
                            const float fraction)
{
    return static_cast<float>(lower) +
           (static_cast<float>(upper) - lower) * fraction;
}

static bool isUhfTx()
{
    return currTxBand == BND_UHF;
}

static float apcForLevel(const uint8_t level)
{
    const bool uhf = isUhfTx();
    const float veryLow = txpwr_very_lo;
    const float low = txpwr_lo;
    const float mid = txpwr_mid;
    const float high = txpwr_hi;

    // The 50 mW step sits this far below the 250 mW calibration point
    const float apc50 = std::max(veryLow - 10.0f, 0.0f);

    switch (level) {
        case TX_POWER_MIN:
            return 0.0f;
        case TX_POWER_25_MW:
        case TX_POWER_10_MW:
        case TX_POWER_5_MW:
        case TX_POWER_1_MW: {
            // Estimates below the calibrated range, trimmed once measured
            const float fraction = tx_power_low_fraction(level) / 1000.0f;
            return std::max(apc50 * fraction + config->txLowTrim, 0.0f);
        }
        case TX_POWER_50_MW:
            return apc50;
        case TX_POWER_250_MW:
            return veryLow;
        case TX_POWER_500_MW:
#ifdef PLATFORM_MDUV3x0P
            return interpolateApc(txpwr_very_lo, txpwr_lo,
                                  uhf ? PLUS_LOW_500_UHF : PLUS_LOW_500_VHF);
#else
            return interpolateApc(txpwr_very_lo, txpwr_lo,
                                  uhf ? LOW_500_FACTOR_UHF : LOW_500_FACTOR_VHF);
#endif
        case TX_POWER_750_MW:
#ifdef PLATFORM_MDUV3x0P
            return interpolateApc(txpwr_very_lo, txpwr_lo,
                                  uhf ? PLUS_LOW_750_UHF : PLUS_LOW_750_VHF);
#else
            return interpolateApc(txpwr_very_lo, txpwr_lo,
                                  uhf ? LOW_750_FACTOR_UHF : LOW_750_FACTOR_VHF);
#endif
        case TX_POWER_1_W:
            return low;
        case TX_POWER_2_W:
#ifdef PLATFORM_MDUV3x0P
            return interpolateApc(txpwr_lo, txpwr_mid,
                                  uhf ? PLUS_MID_2W_UHF : PLUS_MID_2W_VHF);
#else
            return mid;
#endif
        case TX_POWER_3_W:
#ifdef PLATFORM_MDUV3x0P
            return interpolateApc(txpwr_lo, txpwr_mid,
                                  uhf ? PLUS_MID_3W_UHF : PLUS_MID_3W_VHF);
#else
            return interpolateApc(txpwr_mid, txpwr_hi,
                                  uhf ? MID_3W_FACTOR_UHF : MID_3W_FACTOR_VHF);
#endif
        case TX_POWER_LEVEL_7:
#ifdef PLATFORM_MDUV3x0P
            return mid;
#else
            return interpolateApc(txpwr_mid, txpwr_hi,
                                  uhf ? MID_4W_FACTOR_UHF : MID_4W_FACTOR_VHF);
#endif
        case TX_POWER_LEVEL_8:
            return high;
        case TX_POWER_CUSTOM:
        case TX_POWER_LEVEL_COUNT:
            break;
    }
    return low;
}

static float apcForChannelPower(const uint32_t powerMilliwatts)
{
    if (powerMilliwatts == 0U)
        return 0.0f;
    if (powerMilliwatts <= 250U)
        return txpwr_very_lo;
    if (powerMilliwatts < 1000U)
        return interpolateApc(txpwr_very_lo, txpwr_lo,
                              (powerMilliwatts - 250U) / 750.0f);

#ifdef PLATFORM_MDUV3x0P
    if (powerMilliwatts <= 5000U)
        return interpolateApc(txpwr_lo, txpwr_mid,
                              (powerMilliwatts - 1000U) / 4000.0f);
    return interpolateApc(txpwr_mid, txpwr_hi,
                          (std::min<uint32_t>(powerMilliwatts, 10000U) - 5000U) /
                              5000.0f);
#else
    if (powerMilliwatts <= 2000U)
        return interpolateApc(txpwr_lo, txpwr_mid,
                              (powerMilliwatts - 1000U) / 1000.0f);
    return interpolateApc(txpwr_mid, txpwr_hi,
                          (std::min<uint32_t>(powerMilliwatts, 5000U) - 2000U) /
                              3000.0f);
#endif
}

static uint16_t apcDriveFromConfig()
{
    const uint8_t level = config->txPowerLevel < TX_POWER_LEVEL_COUNT
                              ? config->txPowerLevel
                              : static_cast<uint8_t>(TX_POWER_1_W);
    const float selectedApc = apcForLevel(level);
    const uint32_t selectedPower = tx_power_level_mw(level);
    const uint32_t channelPower = config->txPower;
    if (channelPower == 0U)
        return 0U;
    float apc = selectedApc;

    if (level == TX_POWER_CUSTOM) {
        // DHR12L1 is left aligned: the 12-bit custom value goes in bits 15:4
        const uint16_t customApc = static_cast<uint16_t>(
            std::min<uint16_t>(config->txPowerCustom, DAC_MAX) << DAC_SHIFT);
        const uint16_t channelLimit = static_cast<uint16_t>(
            clampApc(apcForChannelPower(channelPower)) * 0xFFU);
        return std::min(customApc, channelLimit);
    } else if ((selectedPower != 0U) && (channelPower < selectedPower)) {
        apc = apcForChannelPower(channelPower);
    }

    const float channelApc = apcForChannelPower(channelPower);
    if (apc > channelApc)
        apc = channelApc;

    return static_cast<uint16_t>(clampApc(apc) * 0xFFU);
}

#ifdef CONFIG_DEVIATION_SETTINGS
/*
 * A modulation value calibrated for the DMR deviation, scaled to targetHz.
 */
static uint8_t scaleMod(const uint8_t cal, const uint16_t targetHz)
{
    const uint32_t value = ((uint32_t) cal * targetHz
                            + (DEVIATION_DMR_HZ / 2)) / DEVIATION_DMR_HZ;

    return (value > UINT8_MAX) ? UINT8_MAX : static_cast<uint8_t>(value);
}
#endif

/*
 * Modes sent through the HR_C6000's own modem and received from its FM copy
 * (docs/specs/digital-on-stock.md).
 */
static bool chipModem(const uint8_t mode)
{
#ifdef CONFIG_CHIP_MODEM
    if (config->chipPath == 0)
        return false;
#endif
#ifdef CONFIG_M17_CHIP
    if (mode == OPMODE_M17)
        return true;
#endif
#if defined(CONFIG_YSF_CHIP) && defined(CONFIG_YSF)
    if (mode == OPMODE_YSF)
        return true;
#endif
    (void) mode;
    return false;
}

#ifdef CONFIG_CHIP_MODEM
/*
 * The symbol driver says when the PA may be on, from the second timeslot
 * (modem-hrc6000.md 10.3). The PA follows it only while armed, from
 * radio_enableTx() to radio_disableRtx() or radio_enableRx(), under the
 * mutex: a late call from the audio thread cannot leave it on.
 */
static pthread_mutex_t symbolPaMutex = PTHREAD_MUTEX_INITIALIZER;
static bool symbolPaArmed;

/*
 * Outer symbol deviation, from the settings (core/settings.h). Through the
 * chip, C4FM targets the deviation divided by 0.946 (modem-hrc6000.md 10.3,
 * docs/hardware-facts.md section 4).
 */
static constexpr uint32_t C4FM_CORRECTION = 946; ///< Per mille.

/// Modem interrupt timeouts, ms, indexed by enum chipTimeout.
static constexpr uint32_t chipTimeoutMs[] = { 200, 100, 400, 800 };

static void symbolPaKey(const bool on)
{
    pthread_mutex_lock(&symbolPaMutex);
    if (on && symbolPaArmed) {
        gpio_setPin(TX_PA_EN);
        gpio_setPin(RF_APC_SW);
    } else {
        gpio_clearPin(TX_PA_EN);
        gpio_clearPin(RF_APC_SW);
    }
    pthread_mutex_unlock(&symbolPaMutex);
}

static void symbolPaArm(const bool arm)
{
    pthread_mutex_lock(&symbolPaMutex);
    symbolPaArmed = arm;
    if (arm == false) {
        gpio_clearPin(TX_PA_EN);
        gpio_clearPin(RF_APC_SW);
    }
    pthread_mutex_unlock(&symbolPaMutex);
}

static uint16_t chipDeviation(const uint8_t mode)
{
    return (mode == OPMODE_M17) ? config->m17DeviationHz
                                : config->ysfDeviationHz;
}

static uint16_t chipDefaultDeviation(const uint8_t mode)
{
    return (mode == OPMODE_M17) ? DEVIATION_M17_HZ : DEVIATION_YSF_HZ;
}

/*
 * Options of the modem chosen in the settings, to test them on the radio.
 */
static void chipOptions()
{
    const uint32_t timeout = chipTimeoutMs[config->chipTimeout];

    C6000symtx_setFormat(config->chipDibits, config->chipIdle);
    C6000symtx_setTimeout(timeout);
    C6000fmrx_setTimeout(timeout);
}

/*
 * The modulation pair of a chip modem mode at the TX frequency: the DMR
 * calibration, made for 1944 Hz, scaled to the mode's target
 * (modem-hrc6000.md 10.3).
 *
 * @return 0, or -ERANGE if a value was clipped.
 */
static int chipModPair(const uint8_t mode, uint8_t *mod2, uint8_t *mod1)
{
    const bool uhf = (currTxBand == BND_UHF);
    const struct CalData *cal = uhf ? &calData.uhfCal : &calData.vhfCal;
    const uint8_t count = uhf ? 9 : 5;

    uint8_t dmrMod2 = interpCalParameter(config->txFrequency, cal->txFreq,
                                         cal->sendIrange, count);
    uint8_t dmrMod1 = interpCalParameter(config->txFrequency, cal->txFreq,
                                         cal->sendQrange, count);

    uint32_t target = chipDeviation(mode);
    if (mode != OPMODE_M17)
        target = (target * 1000 + (C4FM_CORRECTION / 2)) / C4FM_CORRECTION;

    int ret2 = C6000Slots::scaleModulation(dmrMod2, target, mod2);
    int ret1 = C6000Slots::scaleModulation(dmrMod1, target, mod1);
    return (ret1 < 0) ? ret1 : ret2;
}

void chipModem_stats(struct chipModemStats *stats)
{
    memset(stats, 0, sizeof(*stats));
    C6000symtx_stats(stats);
    C6000fmrx_stats(stats);
}

int chipModem_getDeviation(const uint8_t mode, struct chipModemDeviation *dev)
{
    if (chipModem(mode) == false)
        return -ENOTSUP;

    memset(dev, 0, sizeof(*dev));
    dev->targetHz = chipDeviation(mode);
    dev->defaultHz = chipDefaultDeviation(mode);
    if (currTxBand != BND_NONE)
        dev->clipped = (chipModPair(mode, &dev->mod2, &dev->mod1) < 0) ? 1 : 0;

    return 0;
}
#endif

void radio_init(const rtxStatus_t *rtxState)
{
    config      = rtxState;
    radioStatus = OFF;

    /*
     * Configure RTX GPIOs
     */
    gpio_setMode(VHF_LNA_EN,   OUTPUT);
    gpio_setMode(UHF_LNA_EN,   OUTPUT);
    gpio_setMode(TX_PA_EN,     OUTPUT);
    gpio_setMode(RF_APC_SW,    OUTPUT);
    gpio_setMode(PA_SEL_SW,    OUTPUT);

    gpio_clearPin(VHF_LNA_EN);
    gpio_clearPin(UHF_LNA_EN);
    gpio_clearPin(TX_PA_EN);
    gpio_clearPin(RF_APC_SW);
    gpio_clearPin(PA_SEL_SW);

    // TODO: keep audio connected to HR_C6000, for volume control
#ifndef PLATFORM_DM1701
    gpio_setMode(RX_AUDIO_MUX, OUTPUT);
    gpio_setPin(RX_AUDIO_MUX);
#endif

    /*
     * Configure and enable DAC
     */
    gpio_setMode(APC_REF, ANALOG);

    RCC->APB1ENR |= RCC_APB1ENR_DACEN;
    DAC->CR = DAC_CR_EN1;
    DAC->DHR12R1 = 0;

    /*
     * Load calibration data
     */
    nvm_readCalibData(&calData);

    /*
     * Initialize AT1846S keep AF output disabled at power on.
     * HR_C6000 is initialized in advance by the audio system.
     */
    at1846s.init();
    radio_disableAfOutput();

#ifdef CONFIG_CHIP_MODEM
    C6000symtx_setPaControl(symbolPaKey);
#endif
}

void radio_terminate()
{
    radio_disableRtx();
    C6000.terminate();
    at1846s.terminate();

    DAC->DHR12R1 = 0;
    RCC->APB1ENR &= ~RCC_APB1ENR_DACEN;
}

void radio_setOpmode(const enum opmode mode)
{
    switch(mode)
    {
        case OPMODE_FM:
#ifdef CONFIG_BAND_SCOPE
        // The scope measures and listens in FM, also when entered from DMR
        case OPMODE_SCOPE:
#endif
            at1846s.setOpMode(AT1846S_OpMode::FM);  // AT1846S in FM mode
            C6000.fmMode();                         // HR_C6000 in FM mode
#ifdef CONFIG_FM_MIC_GAIN
            C6000.setInputGain(config->fmMicGain);  // Setting, TYT -3 dB
#endif
            break;

        case OPMODE_DMR:
        case OPMODE_DMR2:
            // Bandwidth first: the DMR settings override part of it
            at1846s.setBandwidth(AT1846S_BW::_12P5);
            at1846s.setOpMode(AT1846S_OpMode::DMR_HRC6000);
            break;

        case OPMODE_M17:
#ifdef CONFIG_YSF
        // C4FM from and to the MCU, as M17
        case OPMODE_YSF:
#endif
        case OPMODE_NXDN:
        case OPMODE_P25:
        case OPMODE_DSTAR:
        // Listens for all of these, and for DMR
        case OPMODE_DETECT:
            at1846s.setOpMode(AT1846S_OpMode::DMR); // AT1846S in DMR mode, disables RX filter
            at1846s.setBandwidth(AT1846S_BW::_25);  // Set bandwidth to 25kHz for proper deviation
            C6000.fmMode();                         // HR_C6000 in FM mode
            #if defined(PLATFORM_DM1701)
            C6000.setInputGain(-6);                 // Input gain in dB, found experimentally
            C6000.writeCfgRegister(0x35, 0x12);     // FM deviation coefficient
            #else
            C6000.setInputGain(MCU_4FSK_GAIN_DB);
            #endif
            break;

        case OPMODE_RTTY:
            at1846s.setOpMode(AT1846S_OpMode::DMR);
            at1846s.setBandwidth(AT1846S_BW::_25);
            C6000.fmMode();
            C6000.setInputGain(MCU_TONE_GAIN_DB);
            break;

#ifdef CONFIG_SONDE
        case OPMODE_SONDE:
#endif
        case OPMODE_POCSAG:
            at1846s.setOpMode(AT1846S_OpMode::DMR);
            at1846s.setBandwidth(AT1846S_BW::_25);
            C6000.fmMode();
            C6000.setInputGain(BASEBAND_GAIN_DB);
            break;

#ifdef CONFIG_APRS
        case OPMODE_APRS:
            at1846s.setOpMode(AT1846S_OpMode::DMR);
            at1846s.setBandwidth(AT1846S_BW::_25);
            C6000.fmMode();
            C6000.setInputGain(MCU_TONE_GAIN_DB);
            break;
#endif

#ifdef CONFIG_OOK
        case OPMODE_OOK:
            at1846s.setOpMode(AT1846S_OpMode::DMR);
            at1846s.setBandwidth(AT1846S_BW::_25);
            C6000.fmMode();
            C6000.setInputGain(+6);
            break;
#endif

#ifdef CONFIG_CW
        case OPMODE_CW:
            at1846s.setOpMode(AT1846S_OpMode::DMR);
            at1846s.setBandwidth(AT1846S_BW::_25);
            C6000.fmMode();
            C6000.setInputGain(MCU_TONE_GAIN_DB);
            break;
#endif

#ifdef CONFIG_SSTV
        case OPMODE_SSTV:
            at1846s.setOpMode(AT1846S_OpMode::DMR);
            at1846s.setBandwidth(AT1846S_BW::_25);
            C6000.fmMode();
            C6000.setInputGain(MCU_TONE_GAIN_DB);
            break;
#endif

        default:
            break;
    }
}

bool radio_checkRxDigitalSquelch()
{
    if (probeTone != 0)
        return at1846s.rxCtcssDetected();
    if (probeDcs != 0)
        return at1846s.rxCdcssDetected(probeDcsInv);
    if (config->rxToneType == TONE_CTCSS)
        return at1846s.rxCtcssDetected();

    return at1846s.rxCdcssDetected(config->rxToneType == TONE_DCS_INV);
}

void radio_enableAfOutput()
{
    // Undocumented register, bits [1:0] seem to enable/disable FM audio RX.
    // TODO: AF output management for DMR mode
    // 0xFD enable FM receive.
    C6000.writeCfgRegister(0x26, 0xFD);
}

void radio_disableAfOutput()
{
    // Undocumented register, disable FM receive
    C6000.writeCfgRegister(0x26, 0xFE);
}

/*
 * Arm the RX tone detector: on the tone of a tone search, else on the
 * configured tone. Disarm it too, or a tone from the previous channel keeps
 * reporting "tone squelch open" on a channel without one.
 */
static void armRxTone()
{
    // CTCSS detection alone: CDCSS detection is switched off with it
    if (probeTone != 0)
    {
        at1846s.enableRxCtcss(probeTone);
    }
    else if (probeDcs != 0)
    {
        at1846s.enableRxCdcss(dcs_word(probeDcs), probeDcsInv);
    }
    else if(config->rxToneEn)
    {
        if (config->rxToneType == TONE_CTCSS)
            at1846s.enableRxCtcss(config->rxTone);
        else
            at1846s.enableRxCdcss(dcs_word(config->rxTone),
                                  config->rxToneType == TONE_DCS_INV);
    }
    else
    {
        at1846s.disableRxCtcss();
    }
}

void radio_enableRx()
{
#ifdef CONFIG_CHIP_MODEM
    symbolPaArm(false);
#endif
    gpio_clearPin(TX_PA_EN);
    gpio_clearPin(RF_APC_SW);
    gpio_clearPin(VHF_LNA_EN);
    gpio_clearPin(UHF_LNA_EN);
    DAC->DHR12R1 = 0;

    if(currRxBand == BND_NONE) return;

    // Through OFF: straight from TX the chip received off frequency until the
    // next configuration, and the HR_C6000 decoded nothing
    C6000.setModOffset(rxModBias);
    at1846s.setFuncMode(AT1846S_FuncMode::OFF);
    setTrimmedFrequency(config->rxFrequency);
    armRxTone(); // The chip takes a DCS code only when RX starts
    at1846s.setFuncMode(AT1846S_FuncMode::RX);

    if(currRxBand == BND_VHF)
    {
        gpio_setPin(VHF_LNA_EN);
    }
    else
    {
        gpio_setPin(UHF_LNA_EN);
    }

    radioStatus = RX;
}

/*
 * Arm the RX tone detector during reception.
 */
static void rearmRxTone()
{
    armRxTone();

    // A DCS code is taken only when RX starts
    if ((probeTone == 0)
        && ((probeDcs != 0)
            || (config->rxToneEn && (config->rxToneType != TONE_CTCSS))))
        at1846s.restart();
}

void radio_probeRxCtcss(const uint16_t tone)
{
    probeTone = tone;
    probeDcs  = 0;
    rearmRxTone();
}

void radio_probeRxDcs(const uint16_t code, const bool inverted)
{
    probeTone   = 0;
    probeDcs    = code;
    probeDcsInv = inverted;
    rearmRxTone();
}

void radio_enableTx()
{
    if(config->txDisable == 1) return;
    const bool pulseKeying =
        (config->opMode == OPMODE_OOK) ||
        ((config->opMode == OPMODE_CW) && config->cwCarrierKeying);
    const bool symbols = chipModem(config->opMode);

    gpio_clearPin(VHF_LNA_EN);
    gpio_clearPin(UHF_LNA_EN);
    gpio_clearPin(TX_PA_EN);
    gpio_clearPin(RF_APC_SW);

    C6000.setModOffset(txModBias);
    freq_t txFrequency = config->txFrequency;
#ifdef CONFIG_TX_FREQ_SHIFT
    if (config->opMode == OPMODE_POCSAG) {
        const freq_t correctedFrequency =
            txFrequency + config->pocsagTxShift;
        if (getBandFromFrequency(correctedFrequency) == currTxBand)
            txFrequency = correctedFrequency;
    }
    if (rtx_isDmrMode(config->opMode))
        txFrequency += config->dmrTxShift;
#endif
#ifdef CONFIG_ANALOG_TX_SHIFT_HZ
    if (analogTxShifted(config->opMode)) {
        const freq_t shifted = txFrequency + CONFIG_ANALOG_TX_SHIFT_HZ;
        if (getBandFromFrequency(shifted) == currTxBand)
            txFrequency = shifted;
    }
#endif

    setTrimmedFrequency(txFrequency);

    DAC->DHR12L1 = apcDriveFromConfig();

    switch(config->opMode)
    {
        case OPMODE_FM:
        {
            FmConfig cfg = (config->bandwidth == BW_12_5) ? FmConfig::BW_12p5kHz
                                                          : FmConfig::BW_25kHz;
            // Through the MCU (core/audio_loop.h) the voice comes from the
            // line input, still pre-emphasised by the HR_C6000
            const TxAudioSource src = config->fmTxMcu ? TxAudioSource::LINE_IN
                                                      : TxAudioSource::MIC;
            C6000.startAnalogTx(src, cfg | FmConfig::PREEMPH_EN);
        }
            break;

        case OPMODE_M17:
#ifdef CONFIG_YSF
        case OPMODE_YSF:
#endif
        case OPMODE_NXDN:
        case OPMODE_DSTAR:
            // Through the chip's modem the symbol stream sets the chip up
            if (symbols == false)
                C6000.startAnalogTx(TxAudioSource::LINE_IN,
                                    FmConfig::BW_25kHz);
            break;

        case OPMODE_RTTY:
            C6000.startAnalogTx(TxAudioSource::LINE_IN, FmConfig::BW_25kHz);
            break;

        case OPMODE_POCSAG:
            C6000.startAnalogTx(TxAudioSource::LINE_IN, FmConfig::BW_25kHz);
            break;

#ifdef CONFIG_APRS
        case OPMODE_APRS:
            C6000.setInputGain(isBaseband() ? BASEBAND_GAIN_DB :
                                              MCU_TONE_GAIN_DB);
            C6000.startAnalogTx(TxAudioSource::LINE_IN, FmConfig::BW_25kHz);
            break;
#endif

        /*
         * Carrier keying selects no audio input and keeps the calibrated
         * modulation magnitudes: the idle line input pulled the carrier
         * through the modulator's DC-coupled point, and zero magnitudes moved
         * it 4 to 12 kHz on each TX start, settling over 0.7 s (measured with
         * an SDR at 433.5 MHz).
         */
#ifdef CONFIG_OOK
        case OPMODE_OOK:
            C6000.startAnalogTx(TxAudioSource::NONE, FmConfig::BW_25kHz);
            break;
#endif

#ifdef CONFIG_CW
        case OPMODE_CW:
            C6000.startAnalogTx(pulseKeying ? TxAudioSource::NONE
                                            : TxAudioSource::LINE_IN,
                                FmConfig::BW_25kHz);
            break;
#endif

#ifdef CONFIG_SSTV
        case OPMODE_SSTV:
            C6000.startAnalogTx(TxAudioSource::LINE_IN, FmConfig::BW_25kHz);
            break;
#endif

        default:
            break;
    }

    //
    // FIXME: workaround to fix a small carrier-only gap which appears at the
    // beginning of each transmission. This problem is particularly evident in
    // M17 mode because it causes the truncation of the preamble sequence.
    // The transmitter settles in this time too, with the PA still off.
    //
    // The tone comes first: the chip takes a DCS code only when TX starts.
    //
    if (config->txToneEn)
        enableTxTone();
    toneTurned = false;

    at1846s.setFuncMode(AT1846S_FuncMode::TX);
    if (!rtx_isDmrMode(config->opMode) && !pulseKeying && !symbols)
        sleepFor(0, 50);

#if defined(CONFIG_OOK) || defined(CONFIG_CW)
    ookTxStart = getTick();
#endif


    if(currTxBand == BND_VHF)
    {
        gpio_clearPin(PA_SEL_SW);
    }
    else
    {
        gpio_setPin(PA_SEL_SW);
    }

    // In DMR mode the power amplifier is keyed per burst by the DMR driver.
    // In pulse modes radio_ookTransmit() keys the carrier; with PA hold the
    // PA is enabled now, ahead of the first pulse. Through the chip's modem
    // the symbol driver keys it from the second timeslot.
    if (symbols) {
#ifdef CONFIG_CHIP_MODEM
        symbolPaArm(true);
#endif
    } else if (pulseKeying) {
#if defined(CONFIG_OOK) || defined(CONFIG_CW)
        ookHoldPa = config->pulsePaHold;
        if (ookHoldPa)
            gpio_setPin(TX_PA_EN);
#endif
    } else if (!rtx_isDmrMode(config->opMode)) {
        gpio_setPin(TX_PA_EN);
        gpio_setPin(RF_APC_SW);
    }

    if (config->toneEn)
    {
        at1846s.enableTone(17500);
    }

    radioStatus = TX;
}

#ifdef CONFIG_TONE_TAIL
/*
 * Turn the CTCSS tone around, once in a tail: a new configuration writes its
 * frequency again, which leaves the phase alone.
 */
static void turnTxTone()
{
    if (toneTurned)
        return;

    toneTurned = true;
    at1846s.setTxCtcssFreq(config->txTone * 10
                           + toneTail_shiftHz100(config->toneTailTurn));
    sleepFor(0, TONE_TAIL_SHIFT_MS);
    at1846s.setTxCtcssFreq(config->txTone * 10);
}
#endif

void radio_setToneTail(const bool enable)
{
    if ((radioStatus != TX) || (config->txToneEn == 0))
        return;

    if (enable == false) {
        toneTurned = false;
        enableTxTone();
        if (config->txToneType != TONE_CTCSS)
            at1846s.restart();
    }
#ifdef CONFIG_TONE_TAIL
    else if ((config->txToneType == TONE_CTCSS) && (config->toneTailTurn != 0))
        turnTxTone();
    else if ((config->txToneType == TONE_CTCSS) || config->toneTailNoCode)
#else
    else if (config->txToneType == TONE_CTCSS)
#endif
        at1846s.disableTxSubaudio();
    else
        at1846s.enableTxDcsTurnOff();
}

#ifdef CONFIG_ROGER_BEEP
void radio_setTxBeep(const uint16_t freqHz)
{
    if (radioStatus != TX)
        return;

    // Tone 1 register in 0.1 Hz, docs/specs/roger-beep.md
    at1846s.enableTone(freqHz * 10);
}

void radio_endTxBeep()
{
    if (radioStatus != TX)
        return;

    at1846s.disableTone();
}
#endif

#ifdef CONFIG_DTMF_KEYS
void radio_setTxLineIn(const bool line)
{
    if ((radioStatus != TX) || (config->opMode != OPMODE_FM))
        return;

    C6000.setTxAudioSource(line ? TxAudioSource::LINE_IN : TxAudioSource::MIC);
}
#endif

#ifdef CONFIG_BAND_SCOPE
void radio_setRxFrequency(const freq_t freq)
{
    setTrimmedFrequency(freq);
}
#endif

void radio_disableRtx()
{
#ifdef CONFIG_CHIP_MODEM
    symbolPaArm(false);
#endif
#if defined(CONFIG_OOK) || defined(CONFIG_CW)
    ookStopTimer();
#endif
    gpio_clearPin(VHF_LNA_EN);
    gpio_clearPin(UHF_LNA_EN);
    gpio_clearPin(TX_PA_EN);
    gpio_clearPin(RF_APC_SW);
    DAC->DHR12L1 = 0;

    // If we are currently transmitting, stop tone and C6000 TX
    if((radioStatus == TX) && (chipModem(config->opMode) == false))
    {
        C6000.stopAnalogTx();
    }

    at1846s.disableTone();
    at1846s.disableCtcss();
    at1846s.setFuncMode(AT1846S_FuncMode::OFF);
    radioStatus = OFF;
}

void radio_updateConfiguration()
{
#ifdef CONFIG_FM_MIC_GAIN
    // The microphone gain setting may change without a mode change
    if (config->opMode == OPMODE_FM)
        C6000.setInputGain(config->fmMicGain);
#endif

    currRxBand = getBandFromFrequency(config->rxFrequency);
    currTxBand = getBandFromFrequency(config->txFrequency);

    if((currRxBand == BND_NONE) || (currTxBand == BND_NONE)) return;

    /*
     * VCXO bias voltage, separated values for TX and RX to allow for cross-band
     * operation.
     */
    txModBias = calData.vhfCal.freqAdjustMid;
    rxModBias = calData.vhfCal.freqAdjustMid;
    if(currRxBand == BND_UHF) rxModBias = calData.uhfCal.freqAdjustMid;
    if(currTxBand == BND_UHF) txModBias = calData.uhfCal.freqAdjustMid;

    uint8_t calPoints    = 5;
    freq_t  *txCalPoints = calData.vhfCal.txFreq;
    uint8_t *loPwrCal    = calData.vhfCal.txLowPower;
    uint8_t *hiPwrCal    = calData.vhfCal.txHighPower;
    uint8_t *qRangeCal   = (config->opMode == OPMODE_FM)
                         ? calData.vhfCal.analogSendQrange
                         : calData.vhfCal.sendQrange;
    uint8_t *iRangeCal   = calData.vhfCal.sendIrange;

    if(currTxBand == BND_UHF)
    {
        calPoints   = 9;
        txCalPoints = calData.uhfCal.txFreq;
        loPwrCal    = calData.uhfCal.txLowPower;
        hiPwrCal    = calData.uhfCal.txHighPower;
        qRangeCal   = (config->opMode == OPMODE_FM)
                    ? calData.uhfCal.analogSendQrange
                    : calData.uhfCal.sendQrange;
        iRangeCal   = calData.uhfCal.sendIrange;
    }

    // Interpolate factory APC calibration anchors at the selected TX frequency.
    txpwr_lo = interpCalParameter(config->txFrequency, txCalPoints, loPwrCal,
                                                                    calPoints);
    txpwr_hi = interpCalParameter(config->txFrequency, txCalPoints, hiPwrCal,
                                                                    calPoints);

    uint8_t *midPwrCal = currTxBand == BND_UHF
                             ? calData.uhfCal.txMidPower
                             : calData.vhfCal.txMidPower;
    const uint8_t rawLow = txpwr_lo;
    txpwr_mid = interpCalParameter(config->txFrequency, txCalPoints,
                                   midPwrCal, calPoints);

    if (currTxBand == BND_UHF) {
#ifdef PLATFORM_MDUV3x0P
        txpwr_very_lo = scaleApc(rawLow, 0.40f);
        txpwr_lo = scaleApc(txpwr_lo, PLUS_LOW_SCALE_UHF);
        txpwr_mid = scaleApc(txpwr_mid, PLUS_MID_SCALE_UHF);
        txpwr_hi = scaleApc(txpwr_hi, PLUS_HIGH_SCALE_UHF);
#else
        txpwr_very_lo = scaleApc(rawLow, VERY_LOW_FACTOR_UHF);
        txpwr_mid = scaleApc(txpwr_mid, MID_SCALE_UHF);
        txpwr_hi = scaleApc(txpwr_hi, HIGH_SCALE_UHF);
#endif
    } else {
#ifdef PLATFORM_MDUV3x0P
        txpwr_very_lo = scaleApc(rawLow, 0.35f);
        txpwr_lo = scaleApc(txpwr_lo, PLUS_LOW_SCALE_VHF);
        txpwr_mid = scaleApc(txpwr_mid, PLUS_MID_SCALE_VHF);
        txpwr_hi = scaleApc(txpwr_hi, PLUS_HIGH_SCALE_VHF);
#else
        txpwr_very_lo = scaleApc(rawLow, VERY_LOW_FACTOR_VHF);
        txpwr_mid = scaleApc(txpwr_mid, MID_SCALE_VHF);
        txpwr_hi = scaleApc(txpwr_hi, HIGH_SCALE_VHF);
#endif
    }

    // HR_C6000 modulation amplitude
    uint8_t Q = interpCalParameter(config->txFrequency, txCalPoints, qRangeCal,
                                                                     calPoints);
    uint8_t I = 0;

    /*
     * POCSAG is NRZ data down to DC and needs both modulation points in
     * balance: the reference oscillator point (Q) is low-passed by the PLL,
     * the VCO point (I) carries what is above the loop bandwidth. With Q alone,
     * or with the analog FM calibration (balanced for pre-emphasised voice),
     * long runs of equal bits rose to twice the deviation of the first bit
     * after a transition, failing the BCH check in the receiver. Q comes from
     * the analog calibration, I from it with the I/Q ratio of the DMR
     * calibration, which is balanced for a flat 4FSK response.
     */
    if (isBaseband()) {
        uint8_t *analogQ = (currTxBand == BND_UHF)
                         ? calData.uhfCal.analogSendQrange
                         : calData.vhfCal.analogSendQrange;
        uint8_t dmrI = interpCalParameter(config->txFrequency, txCalPoints,
                                          iRangeCal, calPoints);
        uint8_t dmrQ = Q;   // qRangeCal is the DMR table outside FM mode

        Q = interpCalParameter(config->txFrequency, txCalPoints, analogQ,
                               calPoints);
        if (dmrQ != 0) {
            uint32_t i = ((uint32_t) Q * dmrI + (dmrQ / 2)) / dmrQ;
            I = (i > 255) ? 255 : static_cast< uint8_t >(i);
        }
    }

    if ((config->opMode == OPMODE_M17) || (config->opMode == OPMODE_YSF)
        || (config->opMode == OPMODE_NXDN)
        || (config->opMode == OPMODE_DSTAR)) {
        Q = scaleQ(Q, MCU_4FSK_Q_PERCENT);
    } else if (isToneMode(config->opMode) && !isBaseband()) {
        Q = scaleQ(Q, (config->bandwidth == BW_25) ? MCU_TONE_Q_PERCENT_25K
                                                   : MCU_TONE_Q_PERCENT_12K5);
    }

    // DMR also uses the second modulation path, as OpenGD77 HRC6000SetDMR()
    if (rtx_isDmrMode(config->opMode))
        I = interpCalParameter(config->txFrequency, txCalPoints, iRangeCal,
                                                                 calPoints);

#ifdef CONFIG_DEVIATION_SETTINGS
    // The calibration gives 1944 Hz (docs/hardware-facts.md section 4)
    if (rtx_isDmrMode(config->opMode)) {
        I = scaleMod(I, config->dmrDeviationHz);
        Q = scaleMod(Q, config->dmrDeviationHz);
    }
#endif

#ifdef CONFIG_CHIP_MODEM
    if (chipModem(config->opMode)) {
        chipModPair(config->opMode, &I, &Q);
        chipOptions();
    }
#endif

    C6000.setModAmplitude(I, Q);

    // Set bandwidth, only for analog FM mode and the scope, which is FM too
    bool fmBandwidth = (config->opMode == OPMODE_FM);
#ifdef CONFIG_BAND_SCOPE
    fmBandwidth = fmBandwidth || (config->opMode == OPMODE_SCOPE);
#endif
    if(fmBandwidth)
    {
        switch(config->bandwidth)
        {
            case BW_12_5:
                at1846s.setBandwidth(AT1846S_BW::_12P5);
                break;

             case BW_25:
                at1846s.setBandwidth(AT1846S_BW::_25);
                break;

             default:
                 break;
        }
    }

    /*
     * Update VCO frequency and tuning parameters if current operating status
     * is different from OFF.
     * This is done by calling again the corresponding functions, which is safe
     * to do and avoids code duplication.
     */
    if(radioStatus == RX) radio_enableRx();
#if defined(CONFIG_OOK) || defined(CONFIG_CW)
    // Re-entering TX would drop the PA in the middle of a mark and tune the
    // synthesizer again: during a pulse train, which is the whole TX, the
    // new configuration applies from the next TX
    if (ookRunning)
        return;
#endif
    if(radioStatus == TX) radio_enableTx();
}

rssi_t radio_getRssi()
{
    return static_cast< rssi_t >(at1846s.readRSSI());
}

uint8_t radio_getNoise()
{
    return at1846s.readNoise();
}

enum opstatus radio_getStatus()
{
    return radioStatus;
}
