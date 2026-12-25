/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <cerrno>
#include <cstring>

#include "protocols/data/dmr_signal.h"

/*
 * Signalling CSBKs, docs/specs/dmr-extras.md 3. The layouts are the ones of
 * RadioFoundry docs/spec/dmr-data.md section 4; the CRC is the CSBK one of
 * ETSI TS 102 361-1 B.3.12.
 */

static constexpr uint32_t CALLER = 2301234;
static constexpr uint32_t OTHER = 2309876;

static struct dmrSignal make(const enum dmrSignalKind kind, const uint32_t src,
                             const uint32_t dst)
{
    struct dmrSignal sig = {};

    sig.kind = kind;
    sig.src = src;
    sig.dst = dst;
    return sig;
}

static uint32_t id(const uint8_t *csbk)
{
    return (csbk[0] << 16) | (csbk[1] << 8) | csbk[2];
}

TEST_CASE("DMR call alert CSBK layout", "[dmr][csbk]")
{
    uint8_t csbk[DMR_CSBK_BYTES];
    struct dmrSignal sig = make(DMR_SIGNAL_CALL_ALERT, CALLER, OTHER);

    REQUIRE(dmrSignal_encode(&sig, csbk) == 0);
    REQUIRE(csbk[0] == (0x80 | 0x1F));
    REQUIRE(csbk[1] == 0x00);
    REQUIRE(csbk[3] == 0x00);
    // The alerted radio first, the caller second
    REQUIRE(id(csbk + 4) == OTHER);
    REQUIRE(id(csbk + 7) == CALLER);
    REQUIRE(((csbk[10] << 8) | csbk[11]) == dmrSignal_crc(csbk));
}

TEST_CASE("DMR CSBK round trip", "[dmr][csbk]")
{
    uint8_t csbk[DMR_CSBK_BYTES];
    struct dmrSignal out;

    SECTION("call alert")
    {
        struct dmrSignal sig = make(DMR_SIGNAL_CALL_ALERT, CALLER, OTHER);

        REQUIRE(dmrSignal_encode(&sig, csbk) == 0);
        REQUIRE(dmrSignal_decode(csbk, &out));
        REQUIRE(out.kind == DMR_SIGNAL_CALL_ALERT);
        REQUIRE(out.src == CALLER);
        REQUIRE(out.dst == OTHER);
    }

    SECTION("call alert acknowledgement is addressed to the caller")
    {
        // From the alerted radio (src) to the caller (dst)
        struct dmrSignal sig = make(DMR_SIGNAL_CALL_ALERT_ACK, OTHER, CALLER);

        REQUIRE(dmrSignal_encode(&sig, csbk) == 0);
        REQUIRE(csbk[0] == (0x80 | 0x20));
        REQUIRE(id(csbk + 4) == CALLER);
        REQUIRE(id(csbk + 7) == OTHER);
        REQUIRE(dmrSignal_decode(csbk, &out));
        REQUIRE(out.kind == DMR_SIGNAL_CALL_ALERT_ACK);
        REQUIRE(out.src == OTHER);
        REQUIRE(out.dst == CALLER);
    }

    SECTION("radio check request and answer, checker first")
    {
        struct dmrSignal sig = make(DMR_SIGNAL_RADIO_CHECK, CALLER, OTHER);

        REQUIRE(dmrSignal_encode(&sig, csbk) == 0);
        REQUIRE(csbk[0] == (0x80 | 0x24));
        REQUIRE(csbk[1] == 0x10);
        REQUIRE(csbk[3] == 0x00);
        REQUIRE(id(csbk + 4) == CALLER);
        REQUIRE(id(csbk + 7) == OTHER);
        REQUIRE(dmrSignal_decode(csbk, &out));
        REQUIRE(out.kind == DMR_SIGNAL_RADIO_CHECK);
        REQUIRE(out.src == CALLER);
        REQUIRE(out.dst == OTHER);

        sig.kind = DMR_SIGNAL_RADIO_CHECK_ACK;
        REQUIRE(dmrSignal_encode(&sig, csbk) == 0);
        REQUIRE(csbk[3] == 0x80);
        REQUIRE(id(csbk + 4) == CALLER);
        REQUIRE(id(csbk + 7) == OTHER);
        REQUIRE(dmrSignal_decode(csbk, &out));
        REQUIRE(out.kind == DMR_SIGNAL_RADIO_CHECK_ACK);
        REQUIRE(out.src == CALLER);
        REQUIRE(out.dst == OTHER);
    }

    SECTION("emergency alarm to a talkgroup and to a radio")
    {
        struct dmrSignal sig = make(DMR_SIGNAL_EMERGENCY_ALARM, CALLER, 91);

        sig.fid = 0x10;
        sig.group = true;
        REQUIRE(dmrSignal_encode(&sig, csbk) == 0);
        REQUIRE(csbk[0] == (0x80 | 0x27));
        REQUIRE(csbk[1] == 0x10);
        REQUIRE(csbk[2] == 0x00);
        REQUIRE(id(csbk + 4) == 91);
        REQUIRE(id(csbk + 7) == CALLER);
        REQUIRE(dmrSignal_decode(csbk, &out));
        REQUIRE(out.kind == DMR_SIGNAL_EMERGENCY_ALARM);
        REQUIRE(out.group);
        REQUIRE(out.src == CALLER);
        REQUIRE(out.dst == 91);

        sig.group = false;
        sig.dst = OTHER;
        REQUIRE(dmrSignal_encode(&sig, csbk) == 0);
        REQUIRE(csbk[2] == 0x80);
        REQUIRE(dmrSignal_decode(csbk, &out));
        REQUIRE(out.group == false);
        REQUIRE(out.dst == OTHER);
    }

    SECTION("a kind that is not sent")
    {
        struct dmrSignal sig = make(DMR_SIGNAL_NONE, CALLER, OTHER);

        REQUIRE(dmrSignal_encode(&sig, csbk) == -EINVAL);
    }
}

TEST_CASE("DMR CSBK rejects what it does not know", "[dmr][csbk]")
{
    uint8_t csbk[DMR_CSBK_BYTES];
    struct dmrSignal out;
    struct dmrSignal sig = make(DMR_SIGNAL_CALL_ALERT, CALLER, OTHER);

    REQUIRE(dmrSignal_encode(&sig, csbk) == 0);

    SECTION("a flipped bit breaks the CRC")
    {
        csbk[5] ^= 0x01;
        REQUIRE(dmrSignal_decode(csbk, &out) == false);
        REQUIRE(out.kind == DMR_SIGNAL_NONE);
    }

    SECTION("another opcode, such as a repeater wake-up")
    {
        uint8_t wake[DMR_CSBK_BYTES] = { 0xB8, 0x00 };
        uint16_t crc = dmrSignal_crc(wake);

        wake[10] = crc >> 8;
        wake[11] = crc & 0xFF;
        REQUIRE(dmrSignal_decode(wake, &out) == false);
    }

    SECTION("another feature set")
    {
        csbk[1] = 0x68;
        uint16_t crc = dmrSignal_crc(csbk);
        csbk[10] = crc >> 8;
        csbk[11] = crc & 0xFF;
        REQUIRE(dmrSignal_decode(csbk, &out) == false);
    }

    SECTION("a radio check form other than the one sent")
    {
        struct dmrSignal check = make(DMR_SIGNAL_RADIO_CHECK, CALLER, OTHER);

        REQUIRE(dmrSignal_encode(&check, csbk) == 0);
        csbk[1] = 0x00;
        uint16_t crc = dmrSignal_crc(csbk);
        csbk[10] = crc >> 8;
        csbk[11] = crc & 0xFF;
        REQUIRE(dmrSignal_decode(csbk, &out) == false);

        // Another bit of octet 3 is another service on the opcode
        csbk[1] = 0x10;
        csbk[3] = 0x01;
        crc = dmrSignal_crc(csbk);
        csbk[10] = crc >> 8;
        csbk[11] = crc & 0xFF;
        REQUIRE(dmrSignal_decode(csbk, &out) == false);
    }
}

TEST_CASE("DMR CSBK CRC is masked", "[dmr][csbk]")
{
    // An all-zero block does not check as valid: the CRC is inverted
    uint8_t zero[DMR_CSBK_BYTES] = { 0 };
    struct dmrSignal out;

    REQUIRE(dmrSignal_decode(zero, &out) == false);
    REQUIRE(dmrSignal_crc(zero) != 0);
}
