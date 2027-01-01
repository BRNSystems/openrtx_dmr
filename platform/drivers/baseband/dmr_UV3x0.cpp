/*
 * SPDX-FileCopyrightText: Copyright 2019 Kai Ludwig, DG4KLU
 * SPDX-FileCopyrightText: Copyright 2019-2020 Roger Clark, VK3KYY / G4KYF
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * DMR link layer on the HR_C6000, for the TYT MD-UV380 / MD-UV390 family.
 *
 * The slot state machine, timeslot tracking, link control handling and
 * repeater wake-up follow the GPL-era OpenGD77 HR_C6000 driver by Kai Ludwig
 * and Roger Clark, licensed GPL-2.0-or-later: firmware/source/hardware/
 * HR-C6000.c of https://github.com/open-ham/OpenGD77, commit b843c1f.
 * Register values come from that file or from the OpenRTX HR_C6000 driver
 * (HR_C6000_UV3x0.cpp). The threading, the PA and RF switching between bursts
 * and the interface to the rest of OpenRTX are OpenRTX code.
 *
 * Scope: group and private voice calls, simplex (DMO) and repeater (RMO)
 * with repeater wake-up, timeslot and colour code filtering. No hotspot mode,
 * talker alias or data.
 *
 * Threading: the three HR_C6000 interrupt lines (PC0 timeslot, PC1 system,
 * PC2 RF transmit, where connected) are handled by EXTI0-2. The handlers do not touch the SPI,
 * which is shared under a mutex: they gate the power amplifier and queue an
 * event for the driver thread, which runs the slot state machine.
 */

#include "interfaces/dmr.h"
#include "protocols/data/dmr_colorcode.h"
#include "core/memory_profiling.h"
#include "interfaces/delays.h"
#include "peripherals/gpio.h"
#include "drivers/SPI/spi_stm32.h"
#include "drivers/baseband/HR_C6000.h"
#include "drivers/baseband/AT1846S.h"
#include "core/threads.h"
#include "core/trace.h"
#include "core/ambe.h"
#include "hwconfig.h"
#include <kernel/scheduler/scheduler.h>
#include <miosix.h>
#include <pthread.h>
#include <string.h>
#include <errno.h>
#ifdef ENABLE_STDIO
#include <stdio.h>
#endif

#define LC_LENGTH 12   ///< Link control, page 2.
#define BURST_FRAMES 3 ///< AMBE frames per voice burst.
#define BURST_BYTES (BURST_FRAMES * DMR_VOICE_FRAME_BYTES)
#define SUPERFRAME_FRAMES 6
#define RING_FRAMES 24 ///< Eight voice bursts.
/*
 * Encoded frames queued before the first voice burst of a transmission: two
 * bursts, so the encoder may run up to 60 ms late without the link layer
 * sending silence.
 */
#define TX_PREBUFFER_FRAMES (2 * BURST_FRAMES)

/*
 * Received data bursts queued for the protocol layer: a whole message.
 */
#define DATA_RING_BLOCKS 16

#define START_TICK_TIMEOUT 20  ///< Idle slots before a resync.
#define END_TICK_TIMEOUT 13    ///< Slots without data before ending RX.
/*
 * The same after a data burst in simplex. Each of them carries a sync, unlike
 * voice, and the next packet comes with another timing: until the search for
 * it the chip is deaf to its first bursts, the header among them.
 */
#define DATA_TICK_TIMEOUT 4
#define TS_LOCK_MAX 5          ///< Timecode agreements counted.
#define TS_LOCKED 4            ///< Above this the timecode is trusted.
#define TS_DISAGREE_MAX 3      ///< Above this the timecode is resynced.
#define WAKE_TOGGLES 3         ///< Repeater awake: timecode toggles seen.
#define WAKEUP_RETRY_MS 600    ///< As the TYT firmware.
#define WAKEUP_ATTEMPTS 3
#define CC_HOLD_MS 1000        ///< Any colour code: hold after a call.
#define SEEN_CC_MS 3000        ///< A colour code heard stays shown this long.
#define INTERRUPT_TIMEOUT_MS 200
#define LATE_ENTRY_SKIP 2      ///< Voice superframes skipped at late entry.
#define VSPI_SPEED 5250000
#define CPU_CYCLES_PER_MS 168000 ///< STM32F405 at 168 MHz.

/*
 * A burst is 27.5 ms of its 30 ms slot (ETSI TS 102 361-1). The timeslot
 * interrupt that ends the burst slot also ends the burst, as the MD-UV380 has
 * no RF receive interrupt line; one coming within 20 ms of the burst start
 * belongs to the burst's own slot.
 */
#define PA_MIN_ON_CYCLES (20 * CPU_CYCLES_PER_MS)

/*
 * After the last burst, no further timeslot interrupt may come: with no
 * signal the chip in passive timing stops raising them. So the driver thread
 * also ends a burst after 29 ms, and returns to RX TX_OVER_MS after the start
 * of the last burst's slot.
 */
#define PA_MAX_ON_CYCLES (29 * CPU_CYCLES_PER_MS)
#define TX_OVER_MS 35

/*
 * Codec microphone gain in DMR mode: the -12 dB first stage (0xE4 bits 5:4 =
 * 10) and dmrConfig.micGain as the 3 dB second stage, bits 3:0 (HR_C6000
 * gain layout as setInputGain() in HR_Cx000.cpp). The setting's default 5
 * was chosen against the FM level; the OpenRTX FM init leaves 0x27, 6 dB
 * hotter.
 */
#define MIC_GAIN_FIRST_STAGE_M12DB 0x20

#define TG_CALL_FLAG 0x00
#define PC_CALL_FLAG 0x03
#define WAKE_LC_FLAG 0xB8 ///< BS activation, repeater wake-up burst.

/*
 * Service options, octet 2 of the voice LC: bit 7 is the emergency indicator
 * (ETSI TS 102 361-2 7.2.1 service options).
 */
#define SERVICE_EMERGENCY 0x80

/*
 * Talker alias LCs, FLCO 4 to 7 of the standard feature set (ETSI TS 102
 * 361-2 7.1.1.1), as the layout in protocols/data/dmr_alias.h.
 */
#define FLCO_MASK 0x3F
#define FLCO_ALIAS_FIRST 4
#define FLCO_GPS_INFO 8
#define ALIAS_RING_LCS 4 ///< Received alias LCs queued for the protocol layer.
#define ALIAS_LEAD_SUPERFRAMES 3 ///< Voice LC alone, then the alias between.

#define IRQ_TS 0x01
#define IRQ_SYS 0x02
#define IRQ_TX 0x04
#define IRQ_QUEUE_SIZE 16 ///< Power of two, divides 256.

/* Bits of the system interrupt flag register 0x82 */
#define SYS_INT_POST_ACCESS 0x10
#define SYS_INT_RECEIVED_DATA 0x08

/* Register 0x51, received data status */
#define REG51_DATA_TYPE(r) (((r) >> 4) & 0x0F) ///< Or voice frame sequence.
#define REG51_PRIVACY(r) (((r) >> 3) & 0x01)
#define REG51_CRC_ERROR(r) (((r) >> 2) & 0x01)
#define REG51_SYNC_CLASS(r) ((r) & 0x03)

/* Register 0x50, type of the next transmitted burst */
#define BURST_VOICE_LC_HEADER 0x10
#define BURST_TERMINATOR_LC 0x20
#define BURST_BS_ACTIVATION 0x30
#define BURST_VOICE(seq) (0x08 + ((seq) << 4)) ///< Voice frame A to F.
/*
 * The upper nibble is the ETSI data type of the burst, as in the three values
 * above (1, 2 and 3): data header (6) and rate 1/2 data (7) bursts are sent
 * the same way, with their 12-byte payload in the data registers. Rate 3/4
 * (8) has 18 bytes and rate 1 (10) has 24, both ways, from RadioFoundry
 * docs/spec/modem-hrc6000.md, "Payloads"
 * (https://github.com/RadioFoundry/RadioFoundry): verify on radio.
 */
#define BURST_DATA(type) ((type) << 4)
// The control signalling block is data type 3, as BURST_BS_ACTIVATION

/* Register 0x41, next timeslot */
#define NEXT_NOTHING 0x00
#define NEXT_SYNC_FAIL 0x20
#define NEXT_RECEIVE 0x50
#define NEXT_TRANSMIT 0x80

enum SyncClass {
    SYNC_CLASS_HEADER = 0,
    SYNC_CLASS_VOICE = 1,
    SYNC_CLASS_DATA = 2,
    SYNC_CLASS_RC = 3,
};

enum DataType {
    DATA_TYPE_VOICE_LC_HEADER = 1,
    DATA_TYPE_TERMINATOR_LC = 2,
    DATA_TYPE_IDLE = 9, ///< ETSI TS 102 361-1 9.3.6.
};

/* Sync type field of register 0x5F */
#define BS_SYNC 1

enum SlotState {
    IDLE = 0,
    RX_1,
    RX_2,
    RX_END,
    TX_START_1,
    TX_START_2,
    TX_START_3,
    TX_START_4,
    TX_START_5,
    TX_1,
    TX_2,
    TX_END_1,
    TX_END_2,
    TX_END_3_DMO,
    TX_END_3_RMO,
    DATA_1,
    DATA_2,
    WAKE_1,
    WAKE_2,
    WAKE_3,
};

enum WakeState {
    WAKE_NONE = 0,
    WAKE_WAITING,
    WAKE_FAILED,
};

struct frameRing {
    uint8_t data[RING_FRAMES][DMR_VOICE_FRAME_BYTES];
    size_t rd;
    size_t wr;
    size_t count;
};

/*
 * AMBE+2 silence, three frames.
 */
static const uint8_t SILENCE[BURST_BYTES] = {
    0xB9, 0xE8, 0x81, 0x52, 0x61, 0x73, 0x00, 0x2A, 0x6B,
    0xB9, 0xE8, 0x81, 0x52, 0x61, 0x73, 0x00, 0x2A, 0x6B,
    0xB9, 0xE8, 0x81, 0x52, 0x61, 0x73, 0x00, 0x2A, 0x6B,
};

/*
 * Mobile station voice sync pattern, page 1 from register 0x04.
 */
static const uint8_t MS_SYNC[] = { 0xD5, 0xD7, 0xF7, 0x7F, 0xD7, 0x57 };

/*
 * Interrupt events, in arrival order: the slot state machine advances on
 * every timeslot interrupt, and a received burst is only accepted in the
 * right state. Written by the EXTI handlers (same priority, so they do not
 * preempt each other), read by the driver thread.
 */
static volatile uint8_t irqQueue[IRQ_QUEUE_SIZE];
static volatile uint8_t irqWr;
static uint8_t irqRd;

/*
 * The driver thread sleeps until an interrupt event or the 1 ms tick wakes
 * it, so that register 0x41 ("next timeslot") is written within the slot.
 */
static miosix::Thread *volatile driverThread;
static volatile bool tickPending;
static volatile bool tickerRun;
static pthread_t tickerId;
static volatile bool paArmed;
static volatile bool paOn;
static volatile uint32_t paOnCycles;

/*
 * Some radios do not connect the RF transmit interrupt: on an MD-UV390 Plus
 * 10W PC2 follows the MCU's pull resistors (measured), and no burst was ever
 * keyed. There the driver thread keys the PA by the time since the timeslot
 * interrupt. The first symbol leaves about 1 ms before the interrupt of its
 * slot, the last about 27.5 ms after it, and the PA takes about 2.5 ms to
 * rise (measured with an SDR at 433.5 MHz, 1 mW).
 */
#define SLOT_PA_ON_CYCLES (26 * CPU_CYCLES_PER_MS)  ///< In the slot before.
#define SLOT_PA_OFF_CYCLES (28 * CPU_CYCLES_PER_MS) ///< In the burst's slot.
static bool txIntWired;
static volatile bool keyNextSlot;    ///< The next slot carries a burst.
static volatile uint32_t slotCycles; ///< Last timeslot interrupt.

/*
 * What a transmission did, for the trace: bursts scheduled but not keyed are
 * a transmission without a signal.
 */
static uint16_t txScheduled;
static volatile uint16_t txKeyed;

/*
 * Between bursts the AT1846S goes back to RX. It is switched by the driver
 * thread only while the PA is armed: the rtx thread arms it after
 * radio_enableTx() and disarms it, under rfMutex, before radio_enableRx(), so
 * the two threads never drive the AT1846S together.
 */
static pthread_mutex_t rfMutex = PTHREAD_MUTEX_INITIALIZER;
static bool rfTx;        ///< AT1846S in TX, under rfMutex.
static bool txBurstNext; ///< A burst goes out in the next slot.

/*
 * Debug counters, written by the driver thread only and printed once per
 * second over the USB serial port in builds with ENABLE_STDIO.
 */
#ifdef ENABLE_STDIO
struct dmrStats {
    uint32_t tsIrq;       ///< Timeslot interrupts.
    uint32_t sysIrq;      ///< System interrupts.
    uint32_t irqOverrun;  ///< Interrupt events lost, queue full.
    uint32_t sysMissed;   ///< System interrupts found by polling the line.
    uint32_t rxData;      ///< Received data interrupts.
    uint32_t rxBadCrc;    ///< ... with a CRC error.
    uint32_t rxBadCc;     ///< ... with a different colour code.
    uint32_t rxPrivacy;   ///< ... with the privacy bit set.
    uint32_t rxStart;     ///< Calls started from a header.
    uint32_t rxLate;      ///< Calls started by late entry.
    uint32_t voice;       ///< Voice bursts seen in a call.
    uint32_t voiceSkip;   ///< ... dropped, late entry skip.
    uint32_t voiceSlot;   ///< ... dropped, other slot.
    uint32_t voiceFilter; ///< ... dropped, talkgroup filter.
    uint32_t voicePushed; ///< ... passed to the codec.
    uint32_t lcAccepted;  ///< Link control of a playable call.
    uint32_t lcRejected;  ///< Link control of a filtered call.
    uint32_t endTimeout;  ///< Calls ended by the slot timeout.
    uint32_t endTerm;     ///< Calls ended by a terminator.
    uint32_t endIrq;      ///< Restarts, no interrupt for 200 ms.
    uint32_t txAudio;     ///< TX bursts sent with encoded audio.
    uint32_t txSilence;   ///< TX bursts sent as silence, ring underrun.
    uint32_t txDropped;   ///< Encoded frames dropped, ring full.
    uint32_t txRingMin;   ///< Fewest frames in the ring at a TX burst.
    uint32_t txRingMax;   ///< Most frames in the ring at a TX burst.
    uint32_t txRfLate;    ///< Bursts started with the AT1846S still in RX.
    uint32_t lastDst;     ///< Last link control destination.
    uint32_t lastSrc;     ///< Last link control source.
    uint8_t lastReg51;    ///< Last received data status.
    uint8_t lastReg5F;    ///< Last received sync type.
};

static struct dmrStats stats;
static pthread_t statsThreadId;

#define STAT_INC(field) (stats.field++)
#define STAT_SET(field, value) (stats.field = (value))
#else
#define STAT_INC(field) \
    do {                \
    } while (0)
#define STAT_SET(field, value) \
    do {                       \
    } while (0)
#endif

/* State shared with the rtx thread, under ringMutex */
static pthread_mutex_t ringMutex = PTHREAD_MUTEX_INITIALIZER;
static struct frameRing rxRing;
static struct frameRing txRing;
static struct dmrConfig cfg;
static struct dmrConfig newCfg;
static bool cfgPending;
static bool txPrimed; ///< TX prebuffer filled once.
static struct dmrCallInfo callInfo;
static struct dmrDataBlock dataRing[DATA_RING_BLOCKS]; ///< Under ringMutex.
static uint8_t dataRd;
static uint8_t dataCount;
static struct dmrDataBursts dataTx; ///< Data to send, under ringMutex.
static const uint8_t *dataTxNext;   ///< Payload of the next burst.
static size_t dataTxCount;          ///< Bursts, header and terminator too.
static size_t dataTxPos;
static bool dataTxPending; ///< The transmission is data, not voice.
static bool dataTxCsbk;    ///< ... a control signalling block.
static uint8_t csbkTx[DMR_DATA_BLOCK_BYTES]; ///< Under ringMutex.
static uint8_t aliasTx[DMR_LC_ALIAS_MAX][DMR_LC_ALIAS_BYTES]; ///< As above.
static size_t aliasTxCount;
static bool emergencyTx;  ///< The calls carry the emergency service option.
static uint8_t aliasRing[ALIAS_RING_LCS][DMR_LC_ALIAS_BYTES]; ///< As above.
static uint8_t aliasRd;
static uint8_t aliasCount;
static uint8_t lastAliasLc[DMR_LC_ALIAS_BYTES];
static uint8_t seenColorCode; ///< Last colour code heard in good bursts.
static uint32_t seenTick;     ///< getTick() of that, 0 if none yet.

/* Flags written by the rtx thread, read by the driver thread */
static volatile bool txEnabled;
static volatile bool txActive;
static volatile bool wakeOnly; ///< The transmission ends with the wake-up.
static volatile enum dmrRadioState radioState;
static volatile uint8_t wakeState;

/* Driver thread */
static pthread_t threadId;
static volatile bool running;

/* Slot state machine, driver thread only */
static enum SlotState slotState;
static int timeCode;     ///< Timeslot of the current slot, -1 unknown.
static int lastTimeCode; ///< At the previous received burst.
static int tsLockCount;  ///< Timecode agreements, up to TS_LOCK_MAX.
static int tsDisagree;   ///< Recent timecode disagreements.
static int wakeToggles;  ///< Repeater wake-up: correct toggles seen.
static int wakeTries;
static int tickCount;
static int skipCount;
static int txSequence;
static uint8_t txSuperframe; ///< Voice superframes sent in this call.
static size_t aliasTxPos;    ///< Next alias LC of the rotation.
static bool rxCrcOk;
static bool rxData;           ///< The last good burst was one of data.
static bool rxRepeater;
static uint8_t rxColorCode;
static uint8_t chipColorCode; ///< Colour code the chip is set to.
static struct dmrColorCodes followedCodes; ///< To follow, of all bursts.
static struct dmrColorCodes goodCodes;     ///< To show, of good bursts.
static bool ccHold;           ///< Any colour code: keep the current one.
static uint32_t ccIdleSince;
static int heardSlot = -1;    ///< Timeslot of the call, with anySlot.
static uint8_t previousLc[LC_LENGTH];
static uint32_t receivedDst;  ///< From the link control of the call.
static uint32_t receivedSrc;
static bool receivedPrivate;
static uint32_t lastIrqTick;
static uint32_t wakeDeadline;
static bool txOverPending;    ///< Last burst sent, back to RX once PA off.
static uint32_t txOverAt;     ///< ... not before this tick.
static bool encoderOn;        ///< HR_C6000 vocoder encode started (0x22).

/*
 * Power amplifier gating. Called from interrupt context: GPIO writes only.
 */
static inline void paKey(const bool on)
{
    if (on) {
        gpio_setPin(TX_PA_EN);
        gpio_setPin(RF_APC_SW);
    } else {
        gpio_clearPin(TX_PA_EN);
        gpio_clearPin(RF_APC_SW);
    }

    paOn = on;
}

/*
 * Queue an interrupt event and wake the driver thread. Interrupt context
 * only: the handler must save the context, see EXTI0_IRQHandler().
 */
static inline void irqPush(const uint8_t event)
{
    irqQueue[irqWr % IRQ_QUEUE_SIZE] = event;
    irqWr = irqWr + 1;

    miosix::Thread *t = driverThread;
    if (t == NULL)
        return;

    t->IRQwakeup();
    if (t->IRQgetPriority()
        > miosix::Thread::IRQgetCurrentThread()->IRQgetPriority())
        miosix::Scheduler::IRQfindNextThread();
}

/*
 * A burst starts: PA on, if armed. The driver thread is woken to put the
 * AT1846S in TX, in case the early switch in tick() has not happened yet.
 * Interrupt context, or interrupts disabled.
 */
static inline void burstKey()
{
    if (paArmed == false)
        return;

    paOnCycles = DWT->CYCCNT;
    paKey(true);
    txKeyed = txKeyed + 1;
    irqPush(IRQ_TX);
}

void __attribute__((used)) dmrTsIrq()
{
    EXTI->PR = EXTI_PR_PR0;

    if (paOn && ((DWT->CYCCNT - paOnCycles) > PA_MIN_ON_CYCLES))
        paKey(false);

    // The driver thread was late
    if (keyNextSlot) {
        keyNextSlot = false;
        burstKey();
    }

    slotCycles = DWT->CYCCNT;
    irqPush(IRQ_TS);
}

void __attribute__((used)) dmrSysIrq()
{
    EXTI->PR = EXTI_PR_PR1;
    irqPush(IRQ_SYS);
}

/*
 * RF transmit interrupt: the HR_C6000 is about to send a burst.
 */
void __attribute__((used)) dmrTxIrq()
{
    EXTI->PR = EXTI_PR_PR2;

    if (txIntWired)
        burstKey();
}

/*
 * These handlers may switch to the driver thread, so they save the context,
 * as the DMA handler in stm32_i2s.cpp. Miosix disables interrupt nesting.
 */
void __attribute__((naked)) EXTI0_IRQHandler()
{
    saveContext();
    asm volatile("bl _Z8dmrTsIrqv");
    restoreContext();
}

void __attribute__((naked)) EXTI1_IRQHandler()
{
    saveContext();
    asm volatile("bl _Z9dmrSysIrqv");
    restoreContext();
}

void __attribute__((naked)) EXTI2_IRQHandler()
{
    saveContext();
    asm volatile("bl _Z8dmrTxIrqv");
    restoreContext();
}

static void ringReset(struct frameRing *ring)
{
    ring->rd = 0;
    ring->wr = 0;
    ring->count = 0;
}

static void ringPush(struct frameRing *ring, const uint8_t *frame)
{
    if (ring->count >= RING_FRAMES) {
        ring->rd = (ring->rd + 1) % RING_FRAMES;
        ring->count -= 1;
    }

    memcpy(ring->data[ring->wr], frame, DMR_VOICE_FRAME_BYTES);
    ring->wr = (ring->wr + 1) % RING_FRAMES;
    ring->count += 1;
}

static bool ringPop(struct frameRing *ring, uint8_t *frame)
{
    if (ring->count == 0)
        return false;

    memcpy(frame, ring->data[ring->rd], DMR_VOICE_FRAME_BYTES);
    ring->rd = (ring->rd + 1) % RING_FRAMES;
    ring->count -= 1;
    return true;
}

static inline void writeCfg(const uint8_t reg, const uint8_t val)
{
    C6000.writeCfgRegister(reg, val);
}

static inline uint8_t readCfg(const uint8_t reg)
{
    return C6000.readCfgRegister(reg);
}

/*
 * Voice data goes through the second SPI interface of the HR_C6000 (V_SPI),
 * page 3.
 */
static void vspiWriteBurst(const uint8_t *data)
{
    const uint8_t cmd[2] = { 0x03, 0x00 };

    gpio_clearPin(DMR_VCS);
    spi_send(&c6000_vspi, cmd, sizeof(cmd));
    spi_send(&c6000_vspi, data, BURST_BYTES);
    gpio_setPin(DMR_VCS);
}

static void vspiReadBurst(uint8_t *data)
{
    const uint8_t cmd[2] = { 0x83, 0x00 };

    gpio_clearPin(DMR_VCS);
    spi_send(&c6000_vspi, cmd, sizeof(cmd));
    spi_receive(&c6000_vspi, data, BURST_BYTES);
    gpio_setPin(DMR_VCS);
}

static void setRadioState(const enum dmrRadioState st)
{
    if (st == DMR_RADIO_RX) {
        paArmed = false;
        paKey(false);
    } else {
        txOverPending = false; // A new transmission: stay in TX
    }

    radioState = st;
}

static void pushRxBurst(const uint8_t *burst)
{
    pthread_mutex_lock(&ringMutex);
    for (size_t i = 0; i < BURST_FRAMES; i++)
        ringPush(&rxRing, burst + (i * DMR_VOICE_FRAME_BYTES));
    pthread_mutex_unlock(&ringMutex);
}

static bool popTxBurst(uint8_t *burst)
{
    bool ret = false;

    pthread_mutex_lock(&ringMutex);
#ifdef ENABLE_STDIO
    if (txRing.count < stats.txRingMin)
        stats.txRingMin = txRing.count;
    if (txRing.count > stats.txRingMax)
        stats.txRingMax = txRing.count;
#endif
    size_t needed = txPrimed ? BURST_FRAMES : TX_PREBUFFER_FRAMES;
    if (txRing.count >= needed) {
        for (size_t i = 0; i < BURST_FRAMES; i++)
            ringPop(&txRing, burst + (i * DMR_VOICE_FRAME_BYTES));
        txPrimed = true;
        ret = true;
    }
    pthread_mutex_unlock(&ringMutex);

    return ret;
}

static void setCallActive(const bool active)
{
    pthread_mutex_lock(&ringMutex);
    callInfo.active = active;
    if (active == false) {
        callInfo.srcId = 0;
        callInfo.dstId = 0;
        callInfo.emergency = false;
        callInfo.fid = DMR_FID_ETSI;
    }
    pthread_mutex_unlock(&ringMutex);
}

static int txTimeslot()
{
    return (cfg.timeslot == 2) ? 1 : 0;
}

/*
 * Timeslot filter of the receiver: only the channel's timeslot, or with
 * anySlot that of the call heard first, until it ends.
 */
static bool timeslotOk()
{
    if (cfg.anySlot)
        return (heardSlot < 0) || (timeCode == heardSlot);

    return timeCode == txTimeslot();
}

static bool colorCodeOk()
{
    return rxColorCode == chipColorCode;
}

static void setChipColorCode(const uint8_t cc)
{
    writeCfg(0x1F, cc << 4); // Colour code, upper nibble
    chipColorCode = cc;
}

/*
 * Whether the call being received is played, from its link control.
 */
static bool talkgroupOk()
{
    if (cfg.tgFilter == DMR_TG_FILTER_NONE)
        return true;

    if (receivedPrivate)
        return receivedDst == cfg.ownId;

    if ((receivedDst == DMR_ALL_CALL) || (receivedDst == cfg.dstId))
        return true;

    if (cfg.tgFilter == DMR_TG_FILTER_RXG) {
        for (size_t i = 0; i < cfg.rxGroupSize; i++) {
            if (cfg.rxGroup[i] == receivedDst)
                return true;
        }
    }

    return false;
}

/*
 * A terminator ends the call only for a group call or a private call to us.
 */
static bool callAcceptFilter()
{
    return (receivedPrivate == false) || (receivedDst == cfg.ownId);
}

static void clearReceivedIds()
{
    memset(previousLc, 0x00, sizeof(previousLc));
    receivedDst = 0;
    receivedSrc = 0;
    receivedPrivate = false;
}

/*
 * Transmit in the next timeslot.
 */
static void transmitNextSlot()
{
    writeCfg(0x41, NEXT_TRANSMIT);
    keyNextSlot = !txIntWired;
    txScheduled++;
    txBurstNext = true;
}

/*
 * Put the AT1846S in TX or RX, only while the PA is armed.
 */
static void rfSwitch(const bool tx)
{
    pthread_mutex_lock(&rfMutex);
    if (paArmed && (rfTx != tx)) {
        AT1846S::instance().setFuncMode(tx ? AT1846S_FuncMode::TX :
                                             AT1846S_FuncMode::RX);
        rfTx = tx;
    }
    pthread_mutex_unlock(&rfMutex);
}

/*
 * Restore the DMR registers that the FM mode or a transmission changes, then
 * restart reception.
 */
static void initDigitalRx()
{
    writeCfg(0x01, 0xF0); // Two-point modulation, IF receive
    writeCfg(0x10, 0x6E); // DMR, Tier II, timeslot mode, layer 2, slot 1
    writeCfg(0xE0, 0xC9); // Codec under MCU control, I2S slave
    C6000.setCodecGain(HR_C6000::CODEC_MIC_GAIN,
                       MIC_GAIN_FIRST_STAGE_M12DB | cfg.micGain);
    writeCfg(0x26, 0xFD); // Undocumented, IF ADC
    /*
     * FM audio feedthrough off: the OpenRTX HR_C6000 init turns it on for FM,
     * and in DMR it mixes the received baseband into the audio output.
     */
    writeCfg(0x36, 0x00);

    writeCfg(0x40, 0xC3); // DMR TX and RX enabled, passive timing
    writeCfg(0x41, NEXT_SYNC_FAIL);
    writeCfg(0x41, NEXT_NOTHING);
    writeCfg(0x41, NEXT_SYNC_FAIL);
    writeCfg(0x41, NEXT_RECEIVE);
}

static void writeLc(const uint8_t *lc)
{
    C6000.writeRegs(C6000_SpiOpModes::DATA, 0x00, lc, LC_LENGTH);
}

static void sendLcHeader()
{
    uint8_t lc[LC_LENGTH];

    memset(lc, 0x00, sizeof(lc));
    lc[0] = cfg.privateCall ? PC_CALL_FLAG : TG_CALL_FLAG;
    lc[1] = cfg.fid;
    if (emergencyTx)
        lc[2] = SERVICE_EMERGENCY;
    lc[3] = (cfg.dstId >> 16) & 0xFF;
    lc[4] = (cfg.dstId >> 8) & 0xFF;
    lc[5] = cfg.dstId & 0xFF;
    lc[6] = (cfg.ownId >> 16) & 0xFF;
    lc[7] = (cfg.ownId >> 8) & 0xFF;
    lc[8] = cfg.ownId & 0xFF;

    writeLc(lc);
}

/*
 * Embedded signalling of a voice transmission with extras: the chip takes
 * the LC registers for the embedded LC at the start of each voice
 * superframe (verify on radio), so the registers get either the call's LC or,
 * every other superframe after the first three, the next alias LC. Nothing is
 * written without extras, so the call is as it always was.
 */
static void selectEmbeddedLc()
{
    if ((aliasTxCount == 0) && (emergencyTx == false))
        return;

    uint8_t superframe = txSuperframe++;
    if ((aliasTxCount == 0) || (superframe < ALIAS_LEAD_SUPERFRAMES)
        || ((superframe & 1) == 0)) {
        sendLcHeader();
        return;
    }

    uint8_t lc[LC_LENGTH];
    memset(lc, 0x00, sizeof(lc));
    memcpy(lc, aliasTx[aliasTxPos], DMR_LC_ALIAS_BYTES);
    writeLc(lc);
    aliasTxPos = (aliasTxPos + 1) % aliasTxCount;
}

/*
 * A new call: drop the frames of the previous one and have the codec start
 * from a fresh state (see dmrCallInfo.callSeq).
 */
static void newCall()
{
    setCallActive(false);

    pthread_mutex_lock(&ringMutex);
    ringReset(&rxRing);
    callInfo.callSeq++;
    pthread_mutex_unlock(&ringMutex);
}

static void startRx(const bool lateEntry)
{
    writeCfg(0x41, NEXT_RECEIVE);
    slotState = RX_1;
    skipCount = lateEntry ? LATE_ENTRY_SKIP : 0;
    newCall();
}

static void endRx()
{
    initDigitalRx();
    clearReceivedIds();
    setCallActive(false);
    heardSlot = -1;
    slotState = IDLE;
    tickCount = 0;
}

/*
 * Whether the parameters of the link itself differ, rather than only the
 * call filter or the destination.
 */
static bool linkChanged(const struct dmrConfig *a, const struct dmrConfig *b)
{
    return (a->ownId != b->ownId) || (a->colorCode != b->colorCode)
        || (a->timeslot != b->timeslot) || (a->repeater != b->repeater);
}

/*
 * Take the new channel parameters, outside a transmission. New link
 * parameters are written to the chip, and end a reception in progress; a new
 * destination or filter applies at once.
 *
 * @param force: write the link parameters even if unchanged.
 */
static void applyConfig(const bool force)
{
    pthread_mutex_lock(&ringMutex);
    // What the wider reception left behind ends with it
    const bool narrower = (cfg.anySlot && !newCfg.anySlot)
                       || (cfg.ccAny && !newCfg.ccAny
                           && (chipColorCode != newCfg.colorCode));
    bool link = force || narrower || linkChanged(&cfg, &newCfg);
    cfg = newCfg;
    cfgPending = false;
    seenTick = 0; // Maybe of another channel
    pthread_mutex_unlock(&ringMutex);

    // The microphone gain is no link parameter: it applies at once
    C6000.setCodecGain(HR_C6000::CODEC_MIC_GAIN,
                       MIC_GAIN_FIRST_STAGE_M12DB | cfg.micGain);

    if (link == false)
        return;

    setChipColorCode(cfg.colorCode);
    writeCfg(0x14, cfg.ownId & 0xFF); // Local address
    writeCfg(0x15, (cfg.ownId >> 8) & 0xFF);
    writeCfg(0x16, (cfg.ownId >> 16) & 0xFF);

    if (slotState != IDLE)
        endRx();
}

static void startEncoder()
{
    writeCfg(0x21, 0xA2); // Polite to colour code, reset encode buffer
    writeCfg(0x22, 0x86); // Start vocoder encode, I2S mode
    encoderOn = true;
}

/*
 * Repeater: our timeslot is free, transmit in it.
 */
/*
 * The carrier settles for this many slots before the first burst: 30 ms after
 * the switch to TX it still slid by 250 Hz, and the first burst of a data
 * packet, its header, had bit errors. Even, to stay in our timeslot.
 */
#define TX_SETTLE_SLOTS 2
static uint8_t settleSlots;

/*
 * Common start of a transmission and of a repeater wake-up.
 */
static void prepareTx()
{
    if (chipColorCode != cfg.colorCode)
        setChipColorCode(cfg.colorCode);

    keyNextSlot = false;
    settleSlots = TX_SETTLE_SLOTS;
    txScheduled = 0;
    txKeyed = 0;
}

/*
 * First state of a transmission, once the channel is ours.
 */
static enum SlotState firstTxState()
{
    return dataTxPending ? DATA_2 : TX_START_1;
}

static void transitionToTx()
{
    prepareTx();
    if (dataTxPending == false)
        startEncoder();
    slotState = firstTxState();
    setCallActive(false);
    clearReceivedIds(); // The repeater's echo of our call is read afresh
    setRadioState(DMR_RADIO_TX);
}

/*
 * Start of a transmission from idle: simplex directly, repeater after a
 * wake-up burst.
 */
static void startTxSequence(const enum SlotState first)
{
    prepareTx();
    writeCfg(0x40, 0xE3); // TX and RX enabled, active timing
    if ((dataTxPending == false) && (wakeOnly == false))
        startEncoder();
    clearReceivedIds(); // The repeater's echo of our call is read afresh
    slotState = first;
    wakeDeadline = getTick() + WAKEUP_RETRY_MS;
    setRadioState(DMR_RADIO_TX);
}

/*
 * Link control of the call, read on every system interrupt while receiving.
 */
static void handleAliasLc(const uint8_t *lc)
{
    uint8_t flco = lc[0] & FLCO_MASK;

    if ((lc[1] != DMR_FID_ETSI) || (flco < FLCO_ALIAS_FIRST)
        || (flco > FLCO_GPS_INFO)
        || (memcmp(lastAliasLc, lc, DMR_LC_ALIAS_BYTES) == 0))
        return;

    memcpy(lastAliasLc, lc, DMR_LC_ALIAS_BYTES);

    if (((rxRepeater && (timeslotOk() == false)) || (colorCodeOk() == false)))
        return;

    pthread_mutex_lock(&ringMutex);
    if (aliasCount < ALIAS_RING_LCS) {
        memcpy(aliasRing[(aliasRd + aliasCount) % ALIAS_RING_LCS], lc,
               DMR_LC_ALIAS_BYTES);
        aliasCount++;
    }
    pthread_mutex_unlock(&ringMutex);
}

static void handleLinkControl(const uint8_t *lc, const bool crcOk)
{
    if (crcOk)
        handleAliasLc(lc);

    bool voiceLc = (lc[0] == TG_CALL_FLAG) || (lc[0] == PC_CALL_FLAG);

    if ((crcOk == false) || (voiceLc == false)
        || (memcmp(previousLc, lc, LC_LENGTH) == 0))
        return;

    /*
     * Not remembered when dropped here: the same link control must be read
     * again once the timeslot or the colour code is right.
     */
    if (((rxRepeater && (timeslotOk() == false)) || (colorCodeOk() == false)))
        return;

    receivedPrivate = (lc[0] == PC_CALL_FLAG);
    receivedDst = (lc[3] << 16) | (lc[4] << 8) | lc[5];
    receivedSrc = (lc[6] << 16) | (lc[7] << 8) | lc[8];

    if ((receivedDst == 0) || (receivedSrc == 0))
        return;

    STAT_SET(lastDst, receivedDst);
    STAT_SET(lastSrc, receivedSrc);

    if (talkgroupOk() == false) {
        STAT_INC(lcRejected);
        return;
    }

    memcpy(previousLc, lc, LC_LENGTH);
    STAT_INC(lcAccepted);
    pthread_mutex_lock(&ringMutex);
    callInfo.srcId = receivedSrc;
    callInfo.dstId = receivedDst;
    callInfo.privateCall = receivedPrivate;
    callInfo.colorCode = rxColorCode;
    callInfo.fid = lc[1];
    callInfo.emergency = (lc[2] & SERVICE_EMERGENCY) != 0;
    pthread_mutex_unlock(&ringMutex);
}

/*
 * A voice burst of the call: passed to the codec if it is in our slot and
 * the call passes the filters.
 */
static void handleVoiceBurst(const int sequence, const uint8_t syncClass)
{
    if ((syncClass == SYNC_CLASS_DATA) || (sequence < 1) || (sequence > 6))
        return;

    STAT_INC(voice);

    bool notOwn = (receivedSrc != cfg.ownId) && (receivedSrc != 0);
    if ((skipCount != 0) && (notOwn == false)) {
        STAT_INC(voiceSkip);
        return;
    }

    bool inSlot = rxRepeater ? (timeslotOk() && (lastTimeCode != timeCode))
                             : (slotState == RX_1);
    if (inSlot == false) {
        STAT_INC(voiceSlot);
        return;
    }

    if ((talkgroupOk() == false) || (colorCodeOk() == false)) {
        STAT_INC(voiceFilter);
        return;
    }

    uint8_t burst[BURST_BYTES];
    vspiReadBurst(burst);
    pushRxBurst(burst);

    ccHold = true; // Any colour code: keep it while a call plays
    heardSlot = timeCode;
    STAT_INC(voicePushed);
    setCallActive(true);
}

/*
 * A data burst of the channel's timeslot: queued for the protocol layer,
 * which reassembles the packets.
 */
static void handleDataBurst(const int dataType)
{
    bool inSlot = rxRepeater ? timeslotOk()
                             : ((slotState == IDLE) || (slotState == RX_1));
    if ((inSlot == false) || (colorCodeOk() == false))
        return;

    struct dmrDataBlock block;
    C6000.readRegs(C6000_SpiOpModes::DATA, 0x00, block.data,
                   dmr_blockBytes(dataType));
    block.type = dataType;
    block.crcOk = rxCrcOk;

    pthread_mutex_lock(&ringMutex);
    if (dataCount < DATA_RING_BLOCKS) {
        dataRing[(dataRd + dataCount) % DATA_RING_BLOCKS] = block;
        dataCount++;
    }
    pthread_mutex_unlock(&ringMutex);
}

/*
 * The colour code of the signals heard, for the colour code finder, whatever
 * the channel's.
 */
static void noteSeenColorCode(const uint8_t cc)
{
    if (dmrColorCode_heard(&goodCodes, cc)) {
        seenColorCode = cc;
        seenTick = getTick() | 1; // Never 0, which is "none yet"
    }
}

static void handleReceivedData()
{
    uint8_t reg51 = readCfg(0x51);
    int dataType = REG51_DATA_TYPE(reg51);
    uint8_t syncClass = REG51_SYNC_CLASS(reg51);
    bool privacy = REG51_PRIVACY(reg51) != 0;
    rxCrcOk = REG51_CRC_ERROR(reg51) == 0;

    uint8_t reg5F = readCfg(0x5F);
    rxRepeater = ((reg5F & 0x03) == BS_SYNC);

    if (rxCrcOk && (privacy == false))
        noteSeenColorCode(rxColorCode);

    STAT_INC(rxData);
    STAT_SET(lastReg51, reg51);
    STAT_SET(lastReg5F, reg5F);
    if (rxCrcOk == false)
        STAT_INC(rxBadCrc);
    if (colorCodeOk() == false)
        STAT_INC(rxBadCc);
    if (privacy)
        STAT_INC(rxPrivacy);

    // Before the CRC check: data blocks carry no CRC the chip checks
    bool dataBurst =
        (syncClass == SYNC_CLASS_DATA)
        && ((dataType == DMR_DATA_HEADER) || (dataType == DMR_DATA_RATE12)
            || (dataType == DMR_DATA_RATE34) || (dataType == DMR_DATA_RATE1)
            || (dataType == DMR_DATA_CSBK));
    if (dataBurst && (privacy == false) && (slotState < TX_START_1))
        handleDataBurst(dataType);

    bool inRx = (slotState == RX_1) || (slotState == RX_2);
    if (inRx && (privacy || (rxCrcOk == false) || (colorCodeOk() == false)))
        return;

    /*
     * Only traffic in our timeslot keeps a reception going: on a repeater the
     * other slot, and idle bursts in the hang time, do not. Nor do bad bursts
     * while idle: the chip also locks on interference, and is deaf to a real
     * signal until it searches for the sync again.
     */
    bool ourSlot = (rxRepeater == false) || timeslotOk();
    bool idle = (syncClass == SYNC_CLASS_DATA) && (dataType == DATA_TYPE_IDLE);
    bool good = rxCrcOk && (privacy == false) && colorCodeOk();
    bool falseLock = (slotState == IDLE) && (good == false);
    if (good)
        rxData = dataBurst;
    if (ourSlot && (idle == false) && (falseLock == false))
        tickCount = 0;

    if (slotState == WAKE_3) {
        if (lastTimeCode != timeCode)
            wakeToggles++;
        else
            wakeToggles = 0;
    }

    /*
     * Terminator: end of the call. On a repeater, only of a call received in
     * our timeslot, and not our own terminator echoed back.
     */
    bool terminator = (syncClass == SYNC_CLASS_DATA)
                   && (dataType == DATA_TYPE_TERMINATOR_LC);
    bool ownEcho = (receivedSrc == cfg.ownId);
    bool endsCall = (rxRepeater == false)
                 || (inRx && timeslotOk() && (ownEcho == false));
    if (terminator && endsCall && callAcceptFilter()) {
        STAT_INC(endTerm);
        slotState = RX_END;
        return;
    }

    if ((slotState != IDLE) && (skipCount > 0)
        && (syncClass != SYNC_CLASS_DATA) && ((dataType & 0x07) == 1))
        skipCount--;

    if (rxCrcOk && (privacy == false) && (slotState < TX_START_1)) {
        if (slotState == IDLE) {
            if (colorCodeOk()) {
                STAT_INC(rxStart);
                startRx(false);
            }
        } else {
            handleVoiceBurst(dataType & 0x07, syncClass);
        }
    }

    if (timeCode != -1)
        lastTimeCode = timeCode;
}

/*
 * Any colour code: while no call holds it, follow the one on the channel.
 */
static void followColorCode()
{
    if ((cfg.ccAny == false) || ccHold)
        return;

    if (dmrColorCode_heard(&followedCodes, rxColorCode)
        && (rxColorCode != chipColorCode))
        setChipColorCode(rxColorCode);
}

static void handleSystemInterrupt()
{
    uint8_t reg82 = readCfg(0x82);
    if (reg82 == 0)
        return;

    rxColorCode = (readCfg(0x52) >> 4) & 0x0F;

    if (txEnabled == false) {
        uint8_t lc[LC_LENGTH];

        followColorCode();
        C6000.readRegs(C6000_SpiOpModes::DATA, 0x00, lc, sizeof(lc));
        handleLinkControl(lc, REG51_CRC_ERROR(readCfg(0x51)) == 0);
    } else {
        ccHold = true; // No colour code change while transmitting
    }

    // Late entry into an ongoing call
    if ((reg82 & SYS_INT_POST_ACCESS) && (slotState == IDLE)) {
        STAT_INC(rxLate);
        startRx(true);
    }

    if (reg82 & SYS_INT_RECEIVED_DATA)
        handleReceivedData();

    writeCfg(0x83, reg82); // Clear the flags handled in this run
}

static void updateTimecode(const int received)
{
    if ((slotState == WAKE_3) || (timeCode == -1)) {
        tsLockCount = 0;
        timeCode = received;
        return;
    }

    timeCode = !timeCode;

    if (timeCode == received) {
        if (tsLockCount < TS_LOCK_MAX)
            tsLockCount++;
        if (tsDisagree > 0)
            tsDisagree--;
        return;
    }

    // A disagreement may be a glitch: resync only after several
    tsDisagree++;
    if (tsLockCount > 0)
        tsLockCount--;

    if (tsDisagree > TS_DISAGREE_MAX) {
        timeCode = received;
        tsDisagree = 0;
        tsLockCount = 0;
    }
}

static void slotRx1()
{
    if (rxRepeater) {
        // Transmit once the repeater is stable and the other slot is active
        bool canTx = txEnabled && (wakeState == WAKE_NONE) && (tsDisagree == 0)
                  && (tsLockCount > TS_LOCKED);
        if (canTx && (timeCode != txTimeslot()))
            transitionToTx();
        return;
    }

    // Simplex: listen to one slot out of two, the other carries nothing
    writeCfg(0x41, NEXT_NOTHING);
    slotState = RX_2;
}

static void slotTx2()
{
    uint8_t burst[BURST_BYTES];
    const uint8_t *data = SILENCE;

    if (txSequence == 0)
        selectEmbeddedLc();

    if (txEnabled) {
        if (popTxBurst(burst)) {
            data = burst;
            STAT_INC(txAudio);
        } else {
            STAT_INC(txSilence);
        }
    }

    vspiWriteBurst(data);
    transmitNextSlot();
    writeCfg(0x50, BURST_VOICE(txSequence));
    txSequence = (txSequence + 1) % SUPERFRAME_FRAMES;
    slotState = TX_1;
}

static void slotTxStart(const bool sendHeader)
{
    if (sendHeader) {
        transmitNextSlot();
        writeCfg(0x50, BURST_VOICE_LC_HEADER);
    } else {
        writeCfg(0x41, NEXT_NOTHING);
    }

    slotState = static_cast< SlotState >(slotState + 1);
}

/*
 * The last burst of a transmission or a wake-up goes out in the slot now
 * starting: back to RX once it is over.
 */
static void txOverAfter(const uint32_t delayMs)
{
    txOverPending = true;
    txOverAt = getTick() + delayMs;
}

static void slotTxEnd2()
{
    txOverAfter(TX_OVER_MS);

    if (cfg.repeater) {
        writeCfg(0x40, 0xC3); // DMR TX and RX enabled, passive timing
        writeCfg(0x41, NEXT_RECEIVE);
        slotState = TX_END_3_RMO;
    } else {
        initDigitalRx();
        slotState = TX_END_3_DMO;
    }
}

/*
 * Data type of the next burst of the packet.
 */
static uint8_t dataTxType()
{
    if (dataTxCsbk || (dataTxPos < dataTx.preambles))
        return DMR_DATA_CSBK;

    const size_t pos = dataTxPos - dataTx.preambles;
    if (pos == 0)
        return DMR_DATA_HEADER;
    if (pos > dataTx.blocks)
        return DMR_DATA_TERMINATOR;

    return dataTx.rate;
}

/*
 * Data: the next burst of the packet goes out in the next slot.
 */
static void slotData2()
{
    const uint8_t type = dataTxType();
    const size_t len = dmr_blockBytes(type);

    C6000.writeRegs(C6000_SpiOpModes::DATA, 0x00, dataTxNext, len);
    transmitNextSlot();
    writeCfg(0x50, BURST_DATA(type));
    dataTxNext += len;
    dataTxPos++;
    if ((dataTxCsbk == false) && (dataTxPos == dataTx.preambles))
        dataTxNext = dataTx.bytes;
    slotState = DATA_1;
}

/*
 * Data: idle slot, or the end of the packet once its last burst is out.
 */
static void slotData1()
{
    if (dataTxPos < dataTxCount) {
        writeCfg(0x41, NEXT_NOTHING);
        slotState = DATA_2;
        return;
    }

    dataTxPending = false;
    txEnabled = false;
    slotTxEnd2();
}

static void slotWake1()
{
    uint8_t lc[LC_LENGTH];

    memset(lc, 0x00, sizeof(lc));
    lc[0] = WAKE_LC_FLAG;
    lc[7] = (cfg.ownId >> 16) & 0xFF;
    lc[8] = (cfg.ownId >> 8) & 0xFF;
    lc[9] = cfg.ownId & 0xFF;

    writeLc(lc);
    writeCfg(0x50, BURST_BS_ACTIVATION);
    transmitNextSlot();
    wakeDeadline = getTick() + WAKEUP_RETRY_MS;
    slotState = WAKE_2;
}

static void slotWake3()
{
    if (wakeToggles > WAKE_TOGGLES) {
        slotState = RX_1;
        wakeState = WAKE_NONE;
        if (wakeOnly)
            txEnabled = false;
    }
}

/*
 * Timeouts on the receive side.
 */
static void rxTimeouts()
{
    if (slotState >= TX_START_1)
        return;

    tickCount++;
    bool inRx = (slotState == RX_1) || (slotState == RX_2);
    int limit = (rxData && (rxRepeater == false)) ? DATA_TICK_TIMEOUT
                                                  : END_TICK_TIMEOUT;

    if (inRx && (tickCount > limit)) {
        STAT_INC(endTimeout);
        endRx();
    } else if ((slotState == IDLE) && (tickCount > START_TICK_TIMEOUT)) {
        endRx();
    }
}

static void handleTimeslot()
{
    uint8_t reg52 = readCfg(0x52);
    updateTimecode((reg52 & 0x04) >> 2);

    if ((slotState >= TX_START_1) && (settleSlots > 0)) {
        settleSlots--;
        writeCfg(0x41, NEXT_NOTHING);
        return;
    }

    switch (slotState) {
        case RX_1:
            slotRx1();
            break;

        case RX_2:
            writeCfg(0x41, NEXT_RECEIVE);
            slotState = RX_1;
            break;

        case RX_END:
            endRx();
            break;

        case TX_START_1:
            sendLcHeader();
            slotTxStart(true);
            break;

        case TX_START_3:
        case TX_START_5:
            slotTxStart(true);
            if (slotState == TX_1) {
                txSequence = 0;
                txSuperframe = 0;
                aliasTxPos = 0;
            }
            break;

        case TX_START_2:
            slotTxStart(false);
            break;

        case TX_START_4:
            // Start with fresh audio
            pthread_mutex_lock(&ringMutex);
            ringReset(&txRing);
            txPrimed = false;
            pthread_mutex_unlock(&ringMutex);
            slotTxStart(false);
            break;

        case TX_1:
            writeCfg(0x41, NEXT_NOTHING);
            if ((txEnabled == false) && (txSequence == 0))
                slotState = TX_END_1;
            else
                slotState = TX_2;
            break;

        case TX_2:
            slotTx2();
            break;

        case TX_END_1:
            // The terminator carries the call's LC, not an alias block
            if (aliasTxCount != 0)
                sendLcHeader();
            vspiWriteBurst(SILENCE);
            transmitNextSlot();
            writeCfg(0x50, BURST_TERMINATOR_LC);
            slotState = TX_END_2;
            break;

        case TX_END_2:
            slotTxEnd2();
            break;

        case TX_END_3_DMO:
            slotState = IDLE;
            break;

        case TX_END_3_RMO:
            skipCount = LATE_ENTRY_SKIP;
            writeCfg(0x41, NEXT_RECEIVE);
            slotState = RX_1;
            break;

        case DATA_1:
            slotData1();
            break;

        case DATA_2:
            slotData2();
            break;

        case WAKE_1:
            slotWake1();
            break;

        case WAKE_2:
            txOverAfter(TX_OVER_MS);
            initDigitalRx();
            wakeToggles = 0;
            tsDisagree = 0;
            slotState = WAKE_3;
            break;

        case WAKE_3:
            slotWake3();
            break;

        default:
            break;
    }

    rxTimeouts();
}

/*
 * A burst is going out. Normally the AT1846S is already in TX; if not, it is
 * switched now.
 */
static void burstStarted()
{
    if (rfTx)
        return;

    STAT_INC(txRfLate);
    rfSwitch(true);
}

/*
 * RF switching between bursts, after a timeslot interrupt. A burst was just
 * scheduled for the next slot, so the slot now starting is idle. The AT1846S
 * stays in TX, the PA off: back from RX its carrier slid by 1.2 kHz during
 * the burst (measured with an SDR), too much for a receiver.
 */
static void afterTimeslot()
{
    if (txBurstNext == false)
        return;

    txBurstNext = false;
    rfSwitch(true);
}

/*
 * End of a transmission or of a wake-up attempt, on the transmit side.
 */
static void txTick(const uint32_t now)
{
    // Start of a transmission
    if (txEnabled && (wakeState == WAKE_NONE) && (slotState == IDLE)) {
        if (cfg.repeater) {
            wakeState = WAKE_WAITING;
            wakeTries = 0;
            startTxSequence(WAKE_1);
        } else {
            startTxSequence(firstTxState());
        }

        lastIrqTick = now;
    }

    // Repeater wake-up retries
    if (txEnabled && (wakeState == WAKE_WAITING)
        && ((int32_t)(now - wakeDeadline) > 0)) {
        wakeTries++;
        if (wakeOnly || (wakeTries > WAKEUP_ATTEMPTS))
            wakeState = WAKE_FAILED;
        else
            startTxSequence(WAKE_1);
    }

    // PTT released, or data given up, while waking the repeater
    if ((txEnabled == false) && (wakeState != WAKE_NONE)
        && (slotState != WAKE_2)) {
        wakeState = WAKE_NONE;
        dataTxPending = false;
        if (slotState >= WAKE_1)
            endRx();
        txOverAfter(0);
    }

    // Last burst sent: back to receive once the PA is off
    if (txOverPending && ((int32_t)(now - txOverAt) >= 0) && (paOn == false)) {
        txOverPending = false;
        setRadioState(DMR_RADIO_RX);
    }

    // Transmission over, or never started
    bool txDone = (slotState < TX_START_1) || (slotState == TX_END_3_DMO)
               || (slotState == TX_END_3_RMO);
    bool txIdle = txDone && (wakeState == WAKE_NONE)
               && (radioState == DMR_RADIO_RX);
    if (txActive && (txEnabled == false) && txIdle) {
        txActive = false;
        trace_event("dmr tx %u bursts, %u keyed", txScheduled, txKeyed);
    }

    /*
     * Stop the vocoder encode, back to the 0x22 value of the chip init: RX
     * audio goes through the DAC FIFO, and RX after a TX glitched while the
     * encoder kept running.
     */
    if (encoderOn && (txActive == false)) {
        writeCfg(0x22, 0x06);
        encoderOn = false;
    }
}

/*
 * Any colour code: release the hold after a second without a call.
 */
static void ccHoldTick(const uint32_t now)
{
    if (cfg.ccAny == false)
        return;

    if (slotState != IDLE) {
        ccIdleSince = now;
    } else if (ccHold && ((now - ccIdleSince) >= CC_HOLD_MS)) {
        ccHold = false;
        dmrColorCode_reset(&followedCodes);
    }
}

/*
 * End a burst no timeslot interrupt ended, see PA_MAX_ON_CYCLES.
 */
static void paTimeout()
{
    miosix::FastInterruptDisableLock dLock;
    if (paOn && ((DWT->CYCCNT - paOnCycles) > PA_MAX_ON_CYCLES))
        paKey(false);
}

/*
 * Without the RF transmit interrupt: PA on shortly before the slot of a
 * burst, off after its last symbol.
 */
static void paBySlotTime()
{
    miosix::FastInterruptDisableLock dLock;
    const uint32_t now = DWT->CYCCNT;
    const uint32_t inSlot = now - slotCycles;

    if (keyNextSlot && (inSlot >= SLOT_PA_ON_CYCLES)) {
        keyNextSlot = false;
        burstKey();
    } else if (paOn && (inSlot >= SLOT_PA_OFF_CYCLES)
               && ((now - paOnCycles) > PA_MIN_ON_CYCLES)) {
        paKey(false);
    }
}

/*
 * Periodic work, every millisecond.
 */
static void tick()
{
    uint32_t now = getTick();

    if (txIntWired)
        paTimeout();
    else
        paBySlotTime();

    // Not mid-transmission: the link control being sent stays as it is
    if (cfgPending && (slotState < TX_START_1))
        applyConfig(false);

    txTick(now);
    ccHoldTick(now);

    // No interrupt for a while: the chip lost track, restart
    if ((slotState != IDLE) && ((now - lastIrqTick) > INTERRUPT_TIMEOUT_MS)) {
        STAT_INC(endIrq);
        endRx();
        timeCode = -1;
        lastTimeCode = 0;
        tsLockCount = 0;
        if (txEnabled == false)
            txOverAfter(0);
        lastIrqTick = now;
    }
}

/*
 * Wake the driver thread for its periodic work. Thread context.
 */
static void wakeDriver()
{
    miosix::FastInterruptDisableLock dLock;
    tickPending = true;
    miosix::Thread *t = driverThread;
    if (t != NULL)
        t->IRQwakeup();
}

/*
 * 1 ms tick for the driver thread: timeouts, TX start, end of burst.
 */
static void *tickerThread(void *arg)
{
    memprof_registerThread("dmr tick");
    (void)arg;

    while (tickerRun) {
        sleepFor(0, 1);
        wakeDriver();
    }

    memprof_finishThread();
    return NULL;
}

/*
 * Sleep until an interrupt event or a tick is pending.
 */
static void waitForWork()
{
    miosix::FastInterruptDisableLock dLock;

    while ((irqRd == irqWr) && (tickPending == false) && running) {
        miosix::Thread::IRQwait();
        {
            miosix::FastInterruptEnableLock eLock(dLock);
            miosix::Thread::yield();
        }
    }

    tickPending = false;
}

static void handleEvents()
{
    // Queue overrun: keep the most recent events
    if ((uint8_t)(irqWr - irqRd) > IRQ_QUEUE_SIZE) {
        STAT_INC(irqOverrun);
        irqRd = irqWr - IRQ_QUEUE_SIZE;
    }

    while (irqRd != irqWr) {
        uint8_t event = irqQueue[irqRd % IRQ_QUEUE_SIZE];
        irqRd++;

        if (event == IRQ_TX) {
            burstStarted();
            continue;
        }

        lastIrqTick = getTick();
        if (event == IRQ_SYS) {
            STAT_INC(sysIrq);
            handleSystemInterrupt();
        } else {
            STAT_INC(tsIrq);
            handleTimeslot();
            afterTimeslot();
        }
    }

    /*
     * The system interrupt line stays low while any flag is set, and only
     * its falling edge interrupts. A flag raised between reading 0x82 and
     * clearing it in 0x83 kept the line low with no new edge: polled here,
     * the pending flags get handled.
     */
    if (gpio_readPin(DMR_SYS_INT) == 0) {
        STAT_INC(sysMissed);
        handleSystemInterrupt();
    }
}

static void *dmrThread(void *arg)
{
    memprof_registerThread("dmr");
    (void)arg;

    {
        miosix::FastInterruptDisableLock dLock;
        driverThread = miosix::Thread::IRQgetCurrentThread();
    }

    while (running) {
        handleEvents();
        tick();
        waitForWork();
    }

    // No more wakeups from the interrupts once the thread is gone
    {
        miosix::FastInterruptDisableLock dLock;
        driverThread = NULL;
    }

    memprof_finishThread();
    return NULL;
}

#ifdef ENABLE_STDIO
/*
 * Print the debug counters once per second. A thread of its own, at low
 * priority: a USB write blocks for up to 500 ms when no host is listening.
 */
static void *statsThread(void *arg)
{
    (void)arg;

    while (running) {
        sleepFor(1, 0);

        struct dmrStats s = stats;
        printf("dmr irq ts %lu sys %lu ovr %lu missed %lu | rx %lu crc %lu "
               "cc %lu priv %lu (chip cc %u rx cc %u, 51 %02X 5F %02X)\r\n",
               s.tsIrq, s.sysIrq, s.irqOverrun, s.sysMissed, s.rxData,
               s.rxBadCrc, s.rxBadCc, s.rxPrivacy, chipColorCode, rxColorCode,
               s.lastReg51, s.lastReg5F);
        printf("    call start %lu late %lu | voice %lu skip %lu slot %lu "
               "filter %lu ok %lu\r\n",
               s.rxStart, s.rxLate, s.voice, s.voiceSkip, s.voiceSlot,
               s.voiceFilter, s.voicePushed);
        printf("    lc ok %lu rej %lu (%lu -> %lu) | end tmo %lu term %lu "
               "irq %lu | slot %d lock %d tc %d bs %d\r\n",
               s.lcAccepted, s.lcRejected, s.lastSrc, s.lastDst, s.endTimeout,
               s.endTerm, s.endIrq, slotState, tsLockCount, timeCode,
               rxRepeater);
        printf("    tx audio %lu silence %lu dropped %lu ring min %lu max %lu"
               " | rf late %lu\r\n",
               s.txAudio, s.txSilence, s.txDropped,
               (s.txRingMin == UINT32_MAX) ? 0UL : s.txRingMin, s.txRingMax,
               s.txRfLate);
        ambe_printStats();
    }

    return NULL;
}
#endif

static void initChip()
{
    /*
     * DMR configuration, on top of the OpenRTX HR_C6000 init. The modulation
     * gains (0x45, 0x46) are set by the radio driver from calibration.
     */
    writeCfg(0x10, 0x6E); // DMR, Tier II, timeslot mode, layer 2, slot 1
    writeCfg(0x01, 0xF0); // Two-point modulation, IF receive
    writeCfg(0xE0, 0xC9); // Codec under MCU control, I2S slave
    writeCfg(0x26, 0xFD); // Undocumented, IF ADC
    writeCfg(0x5F, 0xF0); // Detect MS, BS, TDMA1 and TDMA2 sync
    writeCfg(0x56, 0x00); // Undocumented
    writeCfg(0x5C, 0x09); // Undocumented
    writeCfg(0x11, 0x80); // Local channel mode
    /*
     * Vocoder data over SPI under MCU control. Bit 1 is the "open music" bit,
     * owned by the DAC driver.
     */
    writeCfg(0x06, (readCfg(0x06) & 0x02) | 0x21);
    C6000.writeRegs(C6000_SpiOpModes::AUX, 0x04, MS_SYNC, sizeof(MS_SYNC));
    writeCfg(0x81, 0x19); // Interrupt mask
    writeCfg(0x85, 0x00); // Send start sub-interrupts disabled
    writeCfg(0x87, 0x00); // Send end sub-interrupts disabled
    writeCfg(0x83, 0xFF); // Clear all interrupt flags
    applyConfig(true);
    initDigitalRx();
}

/*
 * The HR_C6000 drives the RF transmit interrupt line high between bursts, so
 * a line that is low with a pull-down is not connected.
 */
static bool probeTxInt()
{
    gpio_setMode(DMR_TX_INT, INPUT_PULL_DOWN);
    sleepFor(0, 2);
    return gpio_readPin(DMR_TX_INT) != 0;
}

static void initInterrupts()
{
    txIntWired = probeTxInt();
    gpio_setMode(DMR_TS_INT, INPUT);
    gpio_setMode(DMR_SYS_INT, INPUT);
    gpio_setMode(DMR_TX_INT, INPUT);

    RCC->APB2ENR |= RCC_APB2ENR_SYSCFGEN;
    __DSB();

    // EXTI0, 1 and 2 on port C, falling edge
    SYSCFG->EXTICR[0] = (SYSCFG->EXTICR[0] & ~0x0FFFu) | SYSCFG_EXTICR1_EXTI0_PC
                      | SYSCFG_EXTICR1_EXTI1_PC | SYSCFG_EXTICR1_EXTI2_PC;

    const uint32_t lines = EXTI_IMR_MR0 | EXTI_IMR_MR1 | EXTI_IMR_MR2;
    EXTI->RTSR &= ~lines;
    EXTI->FTSR |= lines;
    EXTI->PR = lines;
    EXTI->IMR |= lines;

    const IRQn_Type irqs[] = { EXTI0_IRQn, EXTI1_IRQn, EXTI2_IRQn };
    for (size_t i = 0; i < 3; i++) {
        NVIC_ClearPendingIRQ(irqs[i]);
        NVIC_SetPriority(irqs[i], 5);
        NVIC_EnableIRQ(irqs[i]);
    }
}

static void terminateInterrupts()
{
    const uint32_t lines = EXTI_IMR_MR0 | EXTI_IMR_MR1 | EXTI_IMR_MR2;
    EXTI->IMR &= ~lines;

    NVIC_DisableIRQ(EXTI0_IRQn);
    NVIC_DisableIRQ(EXTI1_IRQn);
    NVIC_DisableIRQ(EXTI2_IRQn);
}

static void resetState()
{
    ringReset(&rxRing);
    ringReset(&txRing);
    memset(&callInfo, 0x00, sizeof(callInfo));
    clearReceivedIds();
    irqWr = 0;
    irqRd = 0;
    keyNextSlot = false;
    paArmed = false;
    paOn = false;
    txEnabled = false;
    txActive = false;
    wakeState = WAKE_NONE;
    radioState = DMR_RADIO_RX;
    slotState = IDLE;
    timeCode = -1;
    lastTimeCode = 0;
    tsLockCount = 0;
    tsDisagree = 0;
    tickCount = 0;
    skipCount = 0;
    txOverPending = false;
    encoderOn = false;
    dataTxPending = false;
    dataTxCsbk = false;
    dataRd = 0;
    dataCount = 0;
    aliasRd = 0;
    aliasCount = 0;
    memset(lastAliasLc, 0x00, sizeof(lastAliasLc));
    seenTick = 0;
    ccHold = true;
    ccIdleSince = getTick();
    dmrColorCode_reset(&followedCodes);
    dmrColorCode_reset(&goodCodes);
    lastIrqTick = getTick();

#ifdef ENABLE_STDIO
    memset(&stats, 0x00, sizeof(stats));
    stats.txRingMin = UINT32_MAX;
#endif
}

int dmr_enable(void)
{
    pthread_attr_t attr;
    struct sched_param param;

    // Voice interface on SPI2, clock idle high
    gpio_setMode(DMR_VCS, OUTPUT);
    gpio_setPin(DMR_VCS);
    gpio_setMode(DMR_VCLK, ALTERNATE | ALTERNATE_FUNC(5));
    gpio_setMode(DMR_VMISO, ALTERNATE | ALTERNATE_FUNC(5));
    gpio_setMode(DMR_VMOSI, ALTERNATE | ALTERNATE_FUNC(5));
    int ret = spiStm32_init(&c6000_vspi, VSPI_SPEED, SPI_FLAG_CPOL);
    if (ret < 0)
        return ret;

    // Cycle counter, used to time the bursts in interrupt context
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

    resetState();
    initChip();
    initInterrupts();

    running = true;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 2048);
    param.sched_priority = THREAD_PRIO_RT;
    pthread_attr_setschedparam(&attr, &param);

    if (pthread_create(&threadId, &attr, dmrThread, NULL) != 0) {
        running = false;
        terminateInterrupts();
        return -ENOMEM;
    }

    tickerRun = true;
    pthread_attr_setstacksize(&attr, 512);
    if (pthread_create(&tickerId, &attr, tickerThread, NULL) != 0) {
        tickerRun = false;
        running = false;
        wakeDriver();
        pthread_join(threadId, NULL);
        terminateInterrupts();
        return -ENOMEM;
    }

#ifdef ENABLE_STDIO
    pthread_attr_t statsAttr;
    struct sched_param statsParam;
    pthread_attr_init(&statsAttr);
    // printf with many arguments needs a few kB of stack
    pthread_attr_setstacksize(&statsAttr, 4096);
    statsParam.sched_priority = THREAD_PRIO_LOW;
    pthread_attr_setschedparam(&statsAttr, &statsParam);
    pthread_create(&statsThreadId, &statsAttr, statsThread, NULL);
#endif

    return 0;
}

void dmr_disable(void)
{
    if (running == false)
        return;

    // The ticker keeps waking the driver thread until it has exited
    running = false;
    pthread_join(threadId, NULL);
    tickerRun = false;
    pthread_join(tickerId, NULL);
#ifdef ENABLE_STDIO
    pthread_join(statsThreadId, NULL);
#endif

    terminateInterrupts();
    paArmed = false;
    paKey(false);

    // Back to the OpenRTX FM defaults
    writeCfg(0x22, 0x06); // Vocoder encode stopped
    writeCfg(0x06, readCfg(0x06) & ~0x01); // Vocoder not under MCU control
    writeCfg(0x36, 0x02); // FM audio feedthrough on
    writeCfg(0x40, 0x43); // DMR TX disabled
    writeCfg(0x41, 0x40);
    writeCfg(0x83, 0xFF); // Clear all interrupt flags

    spiStm32_terminate(&c6000_vspi);
}

void dmr_configure(const struct dmrConfig *config)
{
    pthread_mutex_lock(&ringMutex);
    newCfg = *config;
    cfgPending = true;
    pthread_mutex_unlock(&ringMutex);
}

void dmr_startTx(void)
{
    if (txActive)
        return;

    wakeState = WAKE_NONE;
    wakeOnly = false;
    txActive = true;
    txEnabled = true;
}

void dmr_stopTx(void)
{
    // The driver thread sends the terminator, or ends a wake-up attempt
    txEnabled = false;
}

bool dmr_txActive(void)
{
    return txActive;
}

bool dmr_txFailed(void)
{
    return wakeState == WAKE_FAILED;
}

enum dmrRadioState dmr_radioState(void)
{
    return radioState;
}

void dmr_armPa(const bool armed)
{
    // Waits for an AT1846S switch in progress in the driver thread
    pthread_mutex_lock(&rfMutex);
    paArmed = armed && (radioState == DMR_RADIO_TX);
    if (paArmed == false)
        paKey(false);

    // Armed right after radio_enableTx(), which left the AT1846S in TX
    rfTx = paArmed;
    pthread_mutex_unlock(&rfMutex);
}

int dmr_popRxFrame(uint8_t *frame)
{
    pthread_mutex_lock(&ringMutex);
    bool ok = ringPop(&rxRing, frame);
    pthread_mutex_unlock(&ringMutex);

    return ok ? 0 : -EAGAIN;
}

int dmr_pushTxFrame(const uint8_t *frame)
{
    pthread_mutex_lock(&ringMutex);
    bool full = (txRing.count >= RING_FRAMES);
    if (full == false)
        ringPush(&txRing, frame);
    else
        STAT_INC(txDropped);
    pthread_mutex_unlock(&ringMutex);

    return full ? -EAGAIN : 0;
}

int dmr_sendData(const struct dmrDataBursts *bursts)
{
    if (txActive)
        return -EBUSY;

    // The unlock orders these writes before the flags below
    pthread_mutex_lock(&ringMutex);
    dataTx = *bursts;
    dataTxNext = (bursts->preambles != 0) ? bursts->preamble : bursts->bytes;
    dataTxCount = bursts->preambles + 1 + bursts->blocks
                + (bursts->terminator ? 1 : 0);
    dataTxPos = 0;
    dataTxPending = true;
    dataTxCsbk = false;
    pthread_mutex_unlock(&ringMutex);

    wakeState = WAKE_NONE;
    wakeOnly = false;
    txActive = true;
    txEnabled = true;
    return 0;
}

int dmr_sendCsbk(const uint8_t *csbk)
{
    if (txActive)
        return -EBUSY;

    pthread_mutex_lock(&ringMutex);
    memcpy(csbkTx, csbk, DMR_DATA_BLOCK_BYTES);
    dataTxNext = csbkTx;
    dataTxCount = 1;
    dataTxPos = 0;
    dataTxPending = true;
    dataTxCsbk = true;
    pthread_mutex_unlock(&ringMutex);

    wakeState = WAKE_NONE;
    wakeOnly = false;
    txActive = true;
    txEnabled = true;
    return 0;
}

int dmr_wake(void)
{
    if (txActive || (cfg.repeater == false))
        return -EBUSY;

    wakeState = WAKE_NONE;
    wakeOnly = true;
    txActive = true;
    txEnabled = true;
    return 0;
}

void dmr_setTxExtras(const uint8_t (*lc)[DMR_LC_ALIAS_BYTES],
                     const size_t count, const bool emergency)
{
    pthread_mutex_lock(&ringMutex);
    aliasTxCount = (count > DMR_LC_ALIAS_MAX) ? DMR_LC_ALIAS_MAX : count;
    if (aliasTxCount != 0)
        memcpy(aliasTx, lc, aliasTxCount * DMR_LC_ALIAS_BYTES);
    emergencyTx = emergency;
    pthread_mutex_unlock(&ringMutex);
}

int dmr_popRxAlias(uint8_t *lc)
{
    int ret = -EAGAIN;

    pthread_mutex_lock(&ringMutex);
    if (aliasCount > 0) {
        memcpy(lc, aliasRing[aliasRd], DMR_LC_ALIAS_BYTES);
        aliasRd = (aliasRd + 1) % ALIAS_RING_LCS;
        aliasCount--;
        ret = 0;
    }
    pthread_mutex_unlock(&ringMutex);

    return ret;
}

int dmr_popRxData(struct dmrDataBlock *block)
{
    int ret = -EAGAIN;

    pthread_mutex_lock(&ringMutex);
    if (dataCount > 0) {
        *block = dataRing[dataRd];
        dataRd = (dataRd + 1) % DATA_RING_BLOCKS;
        dataCount--;
        ret = 0;
    }
    pthread_mutex_unlock(&ringMutex);

    return ret;
}

void dmr_getCallInfo(struct dmrCallInfo *info)
{
    pthread_mutex_lock(&ringMutex);
    *info = callInfo;
    info->seenColorCode = seenColorCode;
    info->seenValid = (seenTick != 0)
                   && ((uint32_t)(getTick() - seenTick) < SEEN_CC_MS);
    pthread_mutex_unlock(&ringMutex);

    // Read without the lock: a stale value only delays the LED by one update
    enum SlotState st = slotState;
    info->synced = (st == RX_1) || (st == RX_2);
}
