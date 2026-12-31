/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cmath>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "protocols/data/SameDecoder.hpp"
#include "protocols/data/same.h"

/// NWS Instruction 10-1712, A.3.1.
static const std::string TORNADO =
    "ZCZC-WXR-TOR-039173-039051-139069+0030-1591829-KCLE/NWS-";

/**
 * Audio of bursts, made with a sine whose phase goes on.
 */
class Audio
{
public:
    explicit Audio(const float noiseLevel) : noise(noiseLevel)
    {
    }

    void pause(const float seconds)
    {
        for (int i = 0; i < (seconds * 8000); i++)
            put(0.0f);
    }

    void burst(const std::string &text)
    {
        for (const char c : std::string(16, '\xAB') + text) {
            for (int bit = 0; bit < 8; bit++)
                send((static_cast<uint8_t>(c) >> bit) & 1);
        }
    }

    void message(const std::string &a, const std::string &b,
                 const std::string &c)
    {
        for (const std::string &text : { a, b, c }) {
            pause(1.0f);
            burst(text);
        }
        pause(8.0f);
    }

    std::vector<int16_t> samples;
    float markLevel = 1.0f;

private:
    void send(const bool bit)
    {
        until += 8000.0 * 0.00192;
        while (now < until) {
            phase += 2.0 * 3.14159265358979 * (bit ? 2083.3 : 1562.5) / 8000.0;
            put(static_cast<float>(sin(phase)) * (bit ? markLevel : 1.0f));
            now += 1.0;
        }
    }

    void put(const float value)
    {
        samples.push_back(
            static_cast<int16_t>((value * 5000.0f) + (noise * normal(rng))));
    }

    std::mt19937 rng{ 520 };
    std::normal_distribution<float> normal{ 0.0f, 1.0f };
    const float noise;
    double phase = 0.0;
    double now = 0.0;
    double until = 0.0;
};

struct Heard {
    std::string header;
    bool sure;
};

static std::vector<Heard> receive(const std::vector<int16_t> &samples)
{
    static constexpr size_t BLOCK = 160;
    auto decoder = std::make_unique<SameDecoder>();
    std::vector<Heard> heard;

    REQUIRE(sizeof(SameDecoder) < 1200);
    for (size_t pos = 0; (pos + BLOCK) <= samples.size(); pos += BLOCK) {
        if (decoder->update(&samples[pos], BLOCK))
            heard.push_back({ decoder->header(), decoder->isSure() });
    }

    return heard;
}

static std::string describe(const std::string &header, const size_t size = 68)
{
    struct sameAlert alert;
    std::string text(size, 'x');
    REQUIRE(same_parse(header.c_str(), &alert) == (int)header.size());
    same_describe(&alert, &text[0], size);
    REQUIRE(text.find('\0') != std::string::npos);
    return text.c_str();
}

TEST_CASE("SAME header read", "[same]")
{
    struct sameAlert alert;

    REQUIRE(same_parse(TORNADO.c_str(), &alert) == (int)TORNADO.size());
    REQUIRE(std::string(alert.event) == "TOR");
    REQUIRE(std::string(alert.sender) == "KCLE/NWS");
    REQUIRE(alert.placeCount == 3);
    REQUIRE(alert.minutes == 30);
    REQUIRE(alert.day == 159);
    REQUIRE(alert.hour == 18);
    REQUIRE(alert.minute == 29);
    REQUIRE(describe(TORNADO)
            == "Tornado Warning: OH173 OH051 OH069NW, 0:30 from 18:29 UTC");

    // Whole states and the country, an unknown event, a short sender
    REQUIRE(describe("ZCZC-CIV-XYZ-039000-000000-092999+0600-0010000-KTOP    -")
            == "XYZ: OH US 92999, 6:00 from 00:00 UTC");
    REQUIRE(same_parse("ZCZC-CIV-XYZ-039000+0600-0010000-KTOP    -", &alert)
            > 0);
    REQUIRE(std::string(alert.sender) == "KTOP");
}

TEST_CASE("SAME description never too long", "[same]")
{
    std::string places;
    for (int i = 0; i < 31; i++)
        places += "-139069";

    for (const std::string event : { "MEP", "TOR", "EAN", "NMN" }) {
        for (size_t size = 64; size < 300; size++) {
            const std::string header = "ZCZC-WXR-" + event + places
                                     + "+9930-3662359-KCLE/NWS-";
            const std::string text = describe(header, size);
            CAPTURE(text);
            REQUIRE(header.size() == SAME_HEADER_MAX);
            REQUIRE(text.size() < size);
            REQUIRE(text.substr(text.size() - 22) == ", 99:30 from 23:59 UTC");
        }
    }

    REQUIRE(describe("ZCZC-WXR-TOR" + places + "+0030-1591829-KCLE/NWS-")
            == "Tornado Warning: OH069NW OH069NW OH069NW +28, 0:30 from "
               "18:29 UTC");
}

TEST_CASE("SAME headers refused", "[same]")
{
    struct sameAlert alert;

    for (const char *header : {
             "",
             "ZCZC",
             "ZCZC-WXR-TOR+0030-1591829-KCLE/NWS-",
             "ZCZC-ABC-TOR-039173+0030-1591829-KCLE/NWS-",
             "ZCZC-WXR-T0R-039173+0030-1591829-KCLE/NWS-",
             "ZCZC-WXR-TOR-03917A+0030-1591829-KCLE/NWS-",
             "ZCZC-WXR-TOR-039173+0030-1592829-KCLE/NWS-",
             "ZCZC-WXR-TOR-039173+0030-0001829-KCLE/NWS-",
             "ZCZC-WXR-TOR-039173+0030-1591829-KCLE/NWS",
             "NNNN",
         })
        REQUIRE(same_parse(header, &alert) == -EBADMSG);
}

TEST_CASE("SAME tests told from warnings", "[same]")
{
    for (const char *event : { "RWT", "RMT", "NPT", "DMO", "ADR", "NMN" })
        REQUIRE(same_isTest(event));
    for (const char *event : { "TOR", "SVA", "EAN", "CAE", "EVI", "SPS" })
        REQUIRE_FALSE(same_isTest(event));
}

TEST_CASE("SAME alerts chosen by place", "[same]")
{
    const std::string header = "ZCZC-WXR-TOR-039173-139051-017000"
                               "+0030-1591829-KCLE/NWS-";
    const std::string country = "ZCZC-PEP-EAN-000000+0030-1591829-WHITEHSE-";
    struct sameAlert alert;
    REQUIRE(same_parse(header.c_str(), &alert) > 0);

    // One of the counties, a part of one, its state, a state as a whole
    for (const char *wanted :
         { "39173", "39051", "39", "39000", "17031", "12001,39173",
           "1200139173", "12 39051", "OH 39173" })
        REQUIRE(same_isFor(&alert, wanted));
    for (const char *wanted : { "39174", "12", "12001 12003" })
        REQUIRE_FALSE(same_isFor(&alert, wanted));

    // Nothing that says a place: all
    for (const char *wanted : { "", " ", "OH", "123" })
        REQUIRE(same_isFor(&alert, wanted));

    REQUIRE(same_parse(country.c_str(), &alert) > 0);
    REQUIRE(same_isFor(&alert, "39174"));
}

TEST_CASE("SAME received", "[same]")
{
    for (const float level : { 0.6f, 1.0f, 1.6f }) {
        for (const float noise : { 0.0f, 1500.0f }) {
            Audio audio(noise);
            audio.markLevel = level;
            audio.message(TORNADO, TORNADO, TORNADO);
            audio.message("NNNN", "NNNN", "NNNN");
            // Repeated: the same alert, not a new one
            audio.message(TORNADO, TORNADO, TORNADO);

            const auto heard = receive(audio.samples);
            CAPTURE(level, noise);
            REQUIRE(heard.size() == 1);
            REQUIRE(heard[0].header == TORNADO);
            REQUIRE(heard[0].sure);
        }
    }
}

TEST_CASE("SAME longest header", "[same]")
{
    std::string header = "ZCZC-WXR-SVR";
    for (int i = 0; i < 31; i++)
        header += "-0390" + std::to_string(10 + i);
    header += "+0100-0012359-KCLE/NWS-";

    Audio audio(1000.0f);
    audio.message(header, header, header);
    const auto heard = receive(audio.samples);
    REQUIRE(heard.size() == 1);
    REQUIRE(heard[0].header == header);
}

TEST_CASE("SAME majority of three", "[same]")
{
    std::string a = TORNADO;
    std::string b = TORNADO;
    std::string c = TORNADO;
    a[10] = 'x';
    b[20] = '#';
    b[33] = '-'; // The plus sign: this one has no end
    c[45] = '9';

    Audio audio(0.0f);
    audio.message(a, b, c);
    auto heard = receive(audio.samples);
    REQUIRE(heard.size() == 1);
    REQUIRE(heard[0].header == TORNADO);
    REQUIRE(heard[0].sure);

    // Only one is whole
    a[20] = '#';
    Audio poor(0.0f);
    poor.message(a, b, TORNADO);
    heard = receive(poor.samples);
    REQUIRE(heard.size() == 1);
    REQUIRE(heard[0].header == TORNADO);

    // Only one was there at all
    Audio single(0.0f);
    single.burst(TORNADO);
    single.pause(8.0f);
    heard = receive(single.samples);
    REQUIRE(heard.size() == 1);
    REQUIRE_FALSE(heard[0].sure);
}

TEST_CASE("SAME hears nothing in noise", "[same]")
{
    Audio audio(8000.0f);
    audio.pause(300.0f);
    REQUIRE(receive(audio.samples).empty());
}
