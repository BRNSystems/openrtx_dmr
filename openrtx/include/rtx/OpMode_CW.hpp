/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPMODE_CW_H
#define OPMODE_CW_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "OpMode.hpp"
#include "core/audio_path.h"
#include "core/audio_stream.h"
#include "protocols/data/cw.h"
#include "core/selcall.h"
#include "protocols/data/dtmf.h"
#include "protocols/data/hell.h"

#include <cstddef>
#include <memory>

class OpMode_CW : public OpMode
{
public:
    OpMode_CW();
    ~OpMode_CW() override;

    void enable() override;
    void disable() override;
    void update(rtxStatus_t *const status, const bool newCfg) override;

    opmode getID() override
    {
        return OPMODE_CW;
    }

private:
    /**
     * What the audio transmit path sends: the CW message keyed in Morse,
     * or the same text in Hellschreiber, as DTMF digits, or the
     * 5-tone ID of a station to call.
     */
    enum class TxJob : uint8_t {
        CW,
        HELL,
        DTMF,
        SELCALL,
    };

    /**
     * Start sending a text, as CW, Hellschreiber, DTMF or 5-tone.
     *
     * @param txJob: how to send it.
     * @param text: the messenger's message.
     * @return true if the transmission started.
     */
    bool startTx(const TxJob txJob, const char *text);
    bool startAudioTx();

    /**
     * Key the carrier with the pulse timer or modulate it with audio, and
     * have the radio set its modulation for it.
     *
     * @param status: rtx status, its cwCarrierKeying updated.
     * @param carrier: true for carrier keying.
     */
    void setCarrierKeying(rtxStatus_t *const status, const bool carrier);
    size_t renderCw(stream_sample_t *out);
    void updateTx(rtxStatus_t *const status);
    void stopTx();
#ifdef CONFIG_DATA_RX
    bool startRx();
    void updateRx(rtxStatus_t *const status);
    void stopRx();
#endif

    static constexpr size_t TX_BLOCK_SAMPLES = 960U;
    static constexpr size_t TX_BUFFER_SAMPLES = 2U * TX_BLOCK_SAMPLES;
    static constexpr uint32_t TX_SAMPLE_RATE = 48000U;

    struct hell_generator hell;
    struct dtmf_generator dtmf;
    struct selcall_generator selcall;
    std::unique_ptr<struct ook_pulse[]> pulses;
    size_t pulseCount;
    std::unique_ptr<stream_sample_t[]> sampleBuffer;
    streamId txStream;
    pathId txPath;
    size_t pulseIndex;
    uint32_t pulseSamplesRemaining;
    uint32_t tonePhase;
    uint32_t tonePhaseStep;
    long long carrierReadyAt;
    uint8_t flushBlocks;
    TxJob job;
    bool transmitting;
    bool carrierTx;
    bool carrierPending;
    bool messengerTx;
    bool encoderFinished;
#ifdef CONFIG_DATA_RX
    struct cw_decoder decoder;
    std::unique_ptr<stream_sample_t[]> rxBuffer;
    streamId rxStream;
    pathId rxPath;
#endif
};

#endif // OPMODE_CW_H
