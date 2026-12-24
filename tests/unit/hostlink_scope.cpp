/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdint>
#include <vector>

#include "core/hostlink.h"
#include "core/hostlink_foxhunt.h"
#include "core/hostlink_scope.h"
#include "core/state.h"
#include "core/utils.h"

/*
 * The commands run on the global state of the Linux target, without the UI
 * thread: a request stays in state.hostRequest, where the test sees it.
 */
static constexpr uint32_t VHF_FREQ = 145500000;
static constexpr uint32_t OFF_BAND = 300000000;
static constexpr size_t RESP_MAX = 160;

static int scope(const std::vector<uint8_t> &arg, std::vector<uint8_t> &resp)
{
    size_t len = 0;

    resp.assign(RESP_MAX, 0);
    int ret = hostlink_scopeCommand(arg.data(), arg.size(), resp.data(), &len);
    resp.resize(len);

    return ret;
}

static int fox(const std::vector<uint8_t> &arg, std::vector<uint8_t> &resp)
{
    size_t len = 0;

    resp.assign(RESP_MAX, 0);
    int ret = hostlink_foxCommand(arg.data(), arg.size(), resp.data(), &len);
    resp.resize(len);

    return ret;
}

static std::vector<uint8_t> withFreq(const uint8_t op, const uint32_t freq)
{
    std::vector<uint8_t> arg(5);

    arg[0] = op;
    putLe32(arg.data() + 1, freq);
    return arg;
}

static void clearState()
{
    state.hostRequest = HOST_REQUEST_NONE;
    state.scopeActive = false;
    state.scopeListen = false;
    state.foxActive = false;
    state.settings = default_settings;
    state.channel.rx_frequency = VHF_FREQ;
    foxhunt_reset(&state.fox);
}

TEST_CASE("Host link scope settings", "[hostlink][scope]")
{
    std::vector<uint8_t> resp;
    clearState();

    REQUIRE(scope({}, resp) == -EINVAL);
    REQUIRE(scope({ 0x7F }, resp) == -ENOTSUP);
    REQUIRE(scope({ HOSTLINK_SCOPE_GET, 0 }, resp) == -EINVAL);

    REQUIRE(scope({ HOSTLINK_SCOPE_GET }, resp) == 0);
    REQUIRE(resp.size() == 29);
    REQUIRE(resp[0] == 0); // Not open
    REQUIRE(resp[10] == SCOPE_STEP_DEFAULT);
    REQUIRE(resp[11] == SCOPE_BINS_DEFAULT);
    REQUIRE(getLe32(resp.data() + 13) == 12500);
    REQUIRE(resp[17] == 64);

    REQUIRE(scope({ HOSTLINK_SCOPE_SET, 7, 0, 1 }, resp) == -ERANGE);
    REQUIRE(scope({ HOSTLINK_SCOPE_SET, 0, 3, 1 }, resp) == -ERANGE);
    REQUIRE(scope({ HOSTLINK_SCOPE_SET, 0, 0, 2 }, resp) == -ERANGE);
    REQUIRE(scope({ HOSTLINK_SCOPE_SET, 0, 0 }, resp) == -EINVAL);

    // Closed: the settings change, the UI is not asked
    REQUIRE(scope({ HOSTLINK_SCOPE_SET, 6, 2, 0 }, resp) == 0);
    REQUIRE(state.hostRequest == HOST_REQUEST_NONE);
    REQUIRE(scope({ HOSTLINK_SCOPE_GET }, resp) == 0);
    REQUIRE(resp[10] == 6);
    REQUIRE(resp[11] == 2);
    REQUIRE(resp[12] == 0);
    REQUIRE(getLe32(resp.data() + 13) == 100000);
    REQUIRE(resp[17] == 128);

    // Variants: defaults, then every setting at once
    REQUIRE(scope({ HOSTLINK_SCOPE_GET }, resp) == 0);
    REQUIRE(resp[18] == 0);                    // Stop at band edges
    REQUIRE(getLe16(resp.data() + 20) == 500); // Settle, us
    REQUIRE(resp[22] == 0);                    // Drop the 1st reading
    REQUIRE(resp[24] == 1);                    // Peak decay, dB
    REQUIRE((int8_t)resp[26] == -47);          // Bar top, dBm
    REQUIRE(getLe16(resp.data() + 27) == 200); // Event period, ms
    REQUIRE(scope({ HOSTLINK_SCOPE_SET, 3, 1, 1, 1, 4, 0, 0, 0 }, resp)
            == -ERANGE);
    REQUIRE(scope({ HOSTLINK_SCOPE_SET, 3, 1, 1, 2, 0, 0, 0, 0 }, resp)
            == -ERANGE);
    REQUIRE(scope({ HOSTLINK_SCOPE_SET, 3, 1, 1, 1, 3, 1, 3, 3 }, resp) == 0);
    REQUIRE(scope({ HOSTLINK_SCOPE_GET }, resp) == 0);
    REQUIRE(resp[18] == 1);
    REQUIRE(getLe16(resp.data() + 20) == 2000);
    REQUIRE(resp[22] == 1);
    REQUIRE(resp[24] == 0);
    REQUIRE((int8_t)resp[26] == -67);
    // The short form leaves the variants
    REQUIRE(scope({ HOSTLINK_SCOPE_SET, 3, 1, 1 }, resp) == 0);
    REQUIRE(state.settings.scopeWrap == 1);

    // Open: the UI restarts the sweep
    state.scopeActive = true;
    REQUIRE(scope({ HOSTLINK_SCOPE_SET, 3, 1, 1 }, resp) == 0);
    REQUIRE(state.hostRequest == HOST_REQUEST_SCOPE_CONFIG);
    REQUIRE(scope({ HOSTLINK_SCOPE_SET, 3, 1, 1 }, resp) == -EBUSY);
}

TEST_CASE("Host link scope start, stop, listen", "[hostlink][scope]")
{
    std::vector<uint8_t> resp;
    clearState();

    REQUIRE(scope(withFreq(HOSTLINK_SCOPE_START, OFF_BAND), resp) == -ERANGE);
    REQUIRE(scope({ HOSTLINK_SCOPE_START, 1, 2 }, resp) == -EINVAL);

    // No frequency: the channel's
    REQUIRE(scope({ HOSTLINK_SCOPE_START }, resp) == 0);
    REQUIRE(state.hostRequest == HOST_REQUEST_SCOPE_START);
    REQUIRE(state.hostRequestFreq == VHF_FREQ);
    REQUIRE(scope(withFreq(HOSTLINK_SCOPE_START, 433500000), resp) == -EBUSY);

    state.hostRequest = HOST_REQUEST_NONE;
    REQUIRE(scope(withFreq(HOSTLINK_SCOPE_START, 433500000), resp) == 0);
    REQUIRE(state.hostRequestFreq == 433500000);

    // Closed: listening refused, stopping does nothing
    state.hostRequest = HOST_REQUEST_NONE;
    REQUIRE(scope(withFreq(HOSTLINK_SCOPE_LISTEN, VHF_FREQ), resp) == -EPERM);
    REQUIRE(scope({ HOSTLINK_SCOPE_STOP }, resp) == 0);
    REQUIRE(state.hostRequest == HOST_REQUEST_NONE);

    state.scopeActive = true;
    REQUIRE(scope(withFreq(HOSTLINK_SCOPE_LISTEN, OFF_BAND), resp) == -ERANGE);
    REQUIRE(scope(withFreq(HOSTLINK_SCOPE_LISTEN, VHF_FREQ), resp) == 0);
    REQUIRE(state.hostRequest == HOST_REQUEST_SCOPE_LISTEN);
    REQUIRE(state.hostRequestFreq == VHF_FREQ);

    state.hostRequest = HOST_REQUEST_NONE;
    REQUIRE(scope({ HOSTLINK_SCOPE_STOP }, resp) == 0);
    REQUIRE(state.hostRequest == HOST_REQUEST_SCOPE_STOP);
    state.hostRequest = HOST_REQUEST_NONE;
}

TEST_CASE("Host link scope sweeps and events", "[hostlink][scope]")
{
    std::vector<uint8_t> resp;
    uint8_t payload[RESP_MAX];
    clearState();

    // The rtx thread does not run: no sweep
    REQUIRE(scope({ HOSTLINK_SCOPE_READ }, resp) == -ENOENT);

    REQUIRE(scope({ HOSTLINK_SCOPE_EVENTS, 2 }, resp) == -EINVAL);
    REQUIRE(scope({ HOSTLINK_SCOPE_EVENTS, 1, 10, 0 }, resp) == -ERANGE);
    REQUIRE(scope({ HOSTLINK_SCOPE_EVENTS, 1, 0xF4, 0x01 }, resp) == 0);
    REQUIRE(scope({ HOSTLINK_SCOPE_GET }, resp) == 0);
    REQUIRE(getLe16(resp.data() + 27) == 500);
    REQUIRE(scope({ HOSTLINK_SCOPE_EVENTS, 1 }, resp) == 0);
    REQUIRE(hostlink_scopeEvent(payload, 100000) == 0);
    hostlink_scopeEventsOff();
}

TEST_CASE("Host link fox hunt", "[hostlink][foxhunt]")
{
    std::vector<uint8_t> resp;
    uint8_t payload[RESP_MAX];
    clearState();

    REQUIRE(fox({}, resp) == -EINVAL);
    REQUIRE(fox({ 0x7F }, resp) == -ENOTSUP);
    REQUIRE(fox({ HOSTLINK_FOX_GET, 0 }, resp) == -EINVAL);

    REQUIRE(fox({ HOSTLINK_FOX_GET }, resp) == 0);
    REQUIRE(resp.size() == 39);
    REQUIRE(resp[0] == 0); // Not open
    REQUIRE(resp[1] == 1); // Beep on
    REQUIRE(resp[2] == FOXHUNT_PITCH_DEFAULT);
    REQUIRE(getLe16(resp.data() + 8) == 400);
    REQUIRE(getLe16(resp.data() + 10) == 1600);
    REQUIRE(resp[12] == 0); // No maximum
    REQUIRE(getLe32(resp.data() + 24) == 0xFFFFFFFF);
    REQUIRE(getLe16(resp.data() + 28) == 0xFFFF);

    REQUIRE(fox({ HOSTLINK_FOX_SET, 2, 0 }, resp) == -ERANGE);
    REQUIRE(fox({ HOSTLINK_FOX_SET, 0, 3 }, resp) == -ERANGE);
    REQUIRE(fox({ HOSTLINK_FOX_SET, 0 }, resp) == -EINVAL);
    REQUIRE(fox({ HOSTLINK_FOX_SET, 0, 2 }, resp) == 0);
    REQUIRE(fox({ HOSTLINK_FOX_GET }, resp) == 0);
    REQUIRE(resp[1] == 0);
    REQUIRE(resp[2] == 2);
    REQUIRE(getLe16(resp.data() + 10) == 3000);

    // Variants: defaults, then every setting at once
    REQUIRE(resp[31] == FOXHUNT_VOLUME_FOLLOW);
    REQUIRE((int8_t)resp[33] == -40);
    REQUIRE(getLe16(resp.data() + 35) == 600);
    REQUIRE(getLe16(resp.data() + 37) == 600);
    REQUIRE(fox({ HOSTLINK_FOX_SET, 0, 2, 5, 0, 0 }, resp) == -ERANGE);
    REQUIRE(fox({ HOSTLINK_FOX_SET, 0, 2, 2, 3, 2 }, resp) == 0);
    REQUIRE(fox({ HOSTLINK_FOX_GET }, resp) == 0);
    REQUIRE(resp[31] == 50);
    REQUIRE((int8_t)resp[33] == -60);
    REQUIRE(getLe16(resp.data() + 35) == 1000);
    REQUIRE(fox({ HOSTLINK_FOX_EVENTS, 0, 50, 0 }, resp) == -ERANGE);

    // Closed: stopping does nothing, starting asks the UI
    REQUIRE(fox({ HOSTLINK_FOX_STOP }, resp) == 0);
    REQUIRE(state.hostRequest == HOST_REQUEST_NONE);
    REQUIRE(fox({ HOSTLINK_FOX_START }, resp) == 0);
    REQUIRE(state.hostRequest == HOST_REQUEST_FOX_START);
    REQUIRE(fox({ HOSTLINK_FOX_START }, resp) == -EBUSY);
    state.hostRequest = HOST_REQUEST_NONE;

    // Open: start again resets the maximum
    state.foxActive = true;
    foxhunt_update(&state.fox, -80, NULL);
    REQUIRE(fox({ HOSTLINK_FOX_GET }, resp) == 0);
    REQUIRE(resp[0] == 1);
    REQUIRE(resp[12] == 1);
    REQUIRE((int16_t)getLe16(resp.data() + 13) == -80);
    REQUIRE(fox({ HOSTLINK_FOX_START }, resp) == 0);
    REQUIRE(state.hostRequest == HOST_REQUEST_NONE);
    REQUIRE_FALSE(state.fox.hasMax);

    foxhunt_update(&state.fox, -70, NULL);
    REQUIRE(fox({ HOSTLINK_FOX_RESET }, resp) == 0);
    REQUIRE_FALSE(state.fox.hasMax);

    // Events: one every 0.6 s while open
    REQUIRE(fox({ HOSTLINK_FOX_EVENTS, 1 }, resp) == 0); // Default period
    REQUIRE(hostlink_foxEvent(payload, 100000) == 39);
    REQUIRE(payload[0] == 1);
    REQUIRE(hostlink_foxEvent(payload, 100300) == 0);
    REQUIRE(hostlink_foxEvent(payload, 100600) == 39);
    state.foxActive = false;
    REQUIRE(hostlink_foxEvent(payload, 101200) == 0);
    hostlink_foxEventsOff();
    state.foxActive = true;
    REQUIRE(hostlink_foxEvent(payload, 102000) == 0);

    REQUIRE(fox({ HOSTLINK_FOX_STOP }, resp) == 0);
    REQUIRE(state.hostRequest == HOST_REQUEST_FOX_STOP);
    clearState();
}
