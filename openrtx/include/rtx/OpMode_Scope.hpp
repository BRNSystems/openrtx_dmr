/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPMODE_SCOPE_H
#define OPMODE_SCOPE_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "core/audio_path.h"
#include "core/scope.h"
#include "rtx/OpMode.hpp"

/**
 * Band scope: sweeps the bins around rxFrequency and publishes the level of
 * each through rtxStatus.scopeSweep, or listens in FM on rxFrequency while
 * scopeListen is set. It never transmits: PTT is ignored, the UI leaves the
 * scope on PTT.
 */
class OpMode_Scope : public OpMode
{
public:
    /**
     * Constructor.
     */
    OpMode_Scope();

    /**
     * Destructor.
     */
    ~OpMode_Scope();

    /**
     * Allocate the two sweep buffers.
     */
    virtual void enable() override;

    /**
     * Stop the receiver and the audio, free the sweep buffers.
     */
    virtual void disable() override;

    /**
     * Measure bins for at most BUSY_MS, or run the squelch while listening.
     *
     * @param status: the rtx status; scopeSweep is set after each sweep.
     * @param newCfg: a new configuration restarts the sweep.
     */
    virtual void update(rtxStatus_t *const status, const bool newCfg) override;

    /**
     * Get the mode identifier.
     *
     * @return OPMODE_SCOPE.
     */
    virtual opmode getID() override
    {
        return OPMODE_SCOPE;
    }

    /**
     * Check the squelch while listening.
     *
     * @return true if the squelch is open; false while sweeping.
     */
    virtual bool rxSquelchOpen() override;

private:
    /**
     * Start a sweep with the geometry of the configuration, or start
     * listening.
     *
     * @param status: the rtx status.
     */
    void configure(const rtxStatus_t *const status);

    /**
     * Measure the next bin.
     *
     * @param status: the rtx status, for the RSSI offsets.
     * @return true if the bin was the last of the sweep.
     */
    bool measureBin(const rtxStatus_t *const status);

    /**
     * Publish the sweep just completed and start the next one.
     *
     * @param status: the rtx status, where the sweep is published.
     */
    void publish(rtxStatus_t *const status);

    /**
     * FM squelch on rxFrequency while listening, hysteresis as OpMode_FM.
     *
     * @param status: the rtx status.
     */
    void listen(const rtxStatus_t *const status);

    /**
     * Close the squelch and release the audio path.
     */
    void stopListening();

    static constexpr long long BUSY_MS = 5;       ///< Sweep time per update.
    static constexpr unsigned int IDLE_MS = 5;    ///< Sleep after it.
    static constexpr unsigned int LISTEN_MS = 30; ///< Period, listening.

    struct scopeSweep *ready; ///< Last full sweep, published.
    struct scopeSweep *work;  ///< Sweep being measured.
    uint32_t seq;             ///< Number of the next sweep.
    pathId rxAudioPath;       ///< Audio path while listening.
    uint16_t settleUs;        ///< Retune to RSSI read, us.
    uint8_t bin;              ///< Next bin of the work sweep.
    bool listening;           ///< Listening, not sweeping.
    bool keepFirst;           ///< Keep the first RSSI after a retune.
    bool rfSqlOpen;           ///< RF squelch with hysteresis.
    bool sqlOpen;             ///< Audio path open.
};

#endif /* OPMODE_SCOPE_H */
