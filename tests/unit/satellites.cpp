/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

extern "C" {
#include "interfaces/nvmem.h"
}
#include "core/datetime.h"
#include "core/fs.h"
#include "core/sat_list.h"
#include "core/sat_pass.h"
#include "core/sat_track.h"
#include "core/sgp4.h"
#include "interfaces/platform.h"

using Catch::Matchers::WithinAbs;

/*
 * The SGP4 case of Spacetrack Report No. 3, section 13. Its checksums are
 * left out there: complete() adds them.
 */
static const char *const REPORT_1 =
    "1 88888U          80275.98708465  .00073094  13844-3  66816-4 0    8";
static const char *const REPORT_2 =
    "2 88888  72.8435 115.9689 0086731  52.6988 110.5714 16.05824518  105";

// Made up, as an ISS orbit
static const char *const ISS_1 =
    "1 25544U 98067A   26364.51782528  .00016717  00000-0  30375-3 0  999";
static const char *const ISS_2 =
    "2 25544  51.6416 247.4627 0006703 130.5360 325.0288 15.49815308    0";

struct state {
    double minutes;
    double position[3];
    double velocity[3];
};

static std::string complete(const std::string &text)
{
    std::string line = text;
    int sum = 0;

    line.resize(TLE_LINE_CHARS - 1, ' ');
    for (const char c : line)
        sum += (c == '-') ? 1 : (((c >= '0') && (c <= '9')) ? (c - '0') : 0);
    return line + static_cast<char>('0' + (sum % 10));
}

static struct tle elements(const char *line1, const char *line2)
{
    struct tle tle;

    REQUIRE(tle_parse(complete(line1).c_str(), complete(line2).c_str(), &tle)
            == 0);
    return tle;
}

static void compare(const struct tle &tle,
                    const std::vector<struct state> &want, const double km,
                    const double kmPerS)
{
    struct sgp4 orbit;

    REQUIRE(sgp4_init(&orbit, &tle) == 0);
    for (const struct state &w : want) {
        struct sgp4State got;
        INFO("minute " << w.minutes);
        REQUIRE(sgp4_propagate(&orbit, w.minutes, &got) == 0);
        for (int i = 0; i < 3; i++) {
            REQUIRE_THAT(got.position[i], WithinAbs(w.position[i], km));
            REQUIRE_THAT(got.velocity[i], WithinAbs(w.velocity[i], kmPerS));
        }
    }
}

TEST_CASE("SGP4 gives the results of Spacetrack Report No. 3", "[sat][sgp4]")
{
    // Printed there from a single precision program: metres apart
    const std::vector<struct state> want = {
        { 0.0,
          { 2328.97048951, -5995.22076416, 1719.97067261 },
          { 2.91207230, -0.98341546, -7.09081703 } },
        { 360.0,
          { 2456.10705566, -6071.93853760, 1222.89727783 },
          { 2.67938992, -0.44829041, -7.22879231 } },
        { 720.0,
          { 2567.56195068, -6112.50384522, 713.96397400 },
          { 2.44024599, 0.09810869, -7.31995916 } },
        { 1080.0,
          { 2663.09078980, -6115.48229980, 196.39640427 },
          { 2.19611958, 0.65241995, -7.36282432 } },
        { 1440.0,
          { 2742.55133057, -6079.67144775, -326.38095856 },
          { 1.94850229, 1.21106251, -7.35619372 } },
    };

    compare(elements(REPORT_1, REPORT_2), want, 0.02, 0.0001);
}

TEST_CASE("SGP4 agrees with an independent program", "[sat][sgp4]")
{
    /*
     * Vanguard 1, the first case of Vallado et al., "Revisiting Spacetrack
     * Report #3" (AIAA 2006-6753), an eccentric orbit. The python package
     * sgp4 with the WGS72 constants gives the same.
     */
    const struct tle vanguard = elements(
        "1 00005U 58002B   00179.78495062  .00000023  00000-0  28098-4 0  475",
        "2 00005  34.2682 348.7242 1859667 331.7664  19.3264 10.8241915741366");
    const std::vector<struct state> want = {
        { 0.0,
          { 7022.46529266, -1400.08296755, 0.03995155 },
          { 1.893841015, 6.405893759, 4.534807250 } },
        { 360.0,
          { -7154.03120202, -3783.17682504, -3536.19412294 },
          { 4.741887409, -4.151817765, -2.093935425 } },
    };

    compare(vanguard, want, 0.01, 0.00001);
}

TEST_CASE("Element lines that are damaged are refused", "[sat][tle]")
{
    struct tle tle;
    const std::string one = complete(ISS_1);
    const std::string two = complete(ISS_2);

    REQUIRE(tle_parse(one.c_str(), two.c_str(), &tle) == 0);
    REQUIRE(tle.number == 25544);
    REQUIRE(std::string(tle.name) == "25544");
    REQUIRE_THAT(tle.bstar, WithinAbs(0.30375e-3, 1e-12));
    REQUIRE_THAT(tle.eccentricity, WithinAbs(0.0006703, 1e-12));
    // Day 364 of 2026: 9497 days to 2026-01-01
    REQUIRE_THAT(tle.epoch, WithinAbs(9497.0 + 363.51782528, 1e-9));

    std::string bad = two;
    bad[10] = '9';
    REQUIRE(tle_parse(one.c_str(), bad.c_str(), &tle) == -EINVAL);
    REQUIRE(tle_parse(two.c_str(), one.c_str(), &tle) == -EINVAL);
    REQUIRE(tle_parse(one.c_str(), two.substr(0, 60).c_str(), &tle) == -EINVAL);
    REQUIRE(tle_parse("", "", &tle) == -EINVAL);

    tle_setName(&tle, "0 ISS (ZARYA)           ");
    REQUIRE(std::string(tle.name) == "ISS (ZARYA)");
    tle_setName(&tle, "A NAME LONGER THAN THE ROOM");
    REQUIRE(std::string(tle.name) == "A NAME LONGER TH");
}

TEST_CASE("Orbits outside the model are refused", "[sat][sgp4]")
{
    struct sgp4 orbit;
    struct tle tle = elements(ISS_1, ISS_2);

    // Geostationary: one turn a day
    tle.motion = 2.0 * M_PI / 1436.0;
    REQUIRE(sgp4_init(&orbit, &tle) == -ENOTSUP);

    tle = elements(ISS_1, ISS_2);
    tle.eccentricity = 0.2;
    REQUIRE(sgp4_init(&orbit, &tle) == -EDOM);

    // Years later it is long down
    tle = elements(ISS_1, ISS_2);
    struct sgp4State state;
    REQUIRE(sgp4_init(&orbit, &tle) == 0);
    REQUIRE(sgp4_propagate(&orbit, 5.0 * 525960.0, &state) == -EDOM);
}

TEST_CASE("Dates turn into seconds and back", "[datetime]")
{
    datetime_t t = {};
    REQUIRE(datetime_toSeconds(&t) == 0);

    t.date = 1;
    t.month = 1;
    REQUIRE(datetime_toSeconds(&t) == 0);
    t.year = 26;
    REQUIRE(datetime_toSeconds(&t) == 9497U * 86400U);

    // Unix time 1609459199 is 2020-12-31 23:59:59
    t = datetime_fromSeconds(1609459199U - 946684800U);
    REQUIRE(t.year == 20);
    REQUIRE(t.month == 12);
    REQUIRE(t.date == 31);
    REQUIRE(t.hour == 23);
    REQUIRE(t.minute == 59);
    REQUIRE(t.second == 59);

    for (uint32_t day = 0; day < 36525U; day++) {
        const uint32_t s = (day * 86400U) + 3661U;
        t = datetime_fromSeconds(s);
        REQUIRE(datetime_toSeconds(&t) == s);
    }
}

TEST_CASE("Local time goes back over the new year", "[datetime]")
{
    datetime_t utc = {};
    utc.year = 27;
    utc.month = 1;
    utc.date = 1;
    utc.hour = 1;

    const datetime_t local = utcToLocalTime(utc, -10);
    REQUIRE(local.year == 26);
    REQUIRE(local.month == 12);
    REQUIRE(local.date == 31);
    REQUIRE(local.hour == 20);
}

/*
 * Passes over 50 N, 14.5 E, 300 m on 2026-12-31, found second by second with
 * the python package sgp4, the sidereal time of Vallado and WGS84.
 */
static const struct {
    uint32_t start;
    uint32_t peak;
    uint32_t end;
    int startAz;
    int elevation;
    int endAz;
} PASSES[] = {
    { 852025889, 852026050, 852026212, 157, 3, 97 },
    { 852031491, 852031795, 852032101, 214, 24, 74 },
    { 852037258, 852037583, 852037910, 251, 87, 74 },
    { 852043071, 852043397, 852043722, 276, 64, 89 },
    { 852048881, 852049206, 852049529, 287, 66, 118 },
    { 852054697, 852054983, 852055268, 283, 16, 159 },
};
static constexpr uint32_t DAY_START = 9861U * 86400U;

static bool near(const uint32_t a, const uint32_t b)
{
    return ((a > b) ? (a - b) : (b - a)) <= 1U;
}

TEST_CASE("Passes are found as by an independent program", "[sat][pass]")
{
    const struct tle tle = elements(ISS_1, ISS_2);
    struct satellite sat;
    struct satObserver here;
    struct satSearch search;
    struct satPass pass;
    size_t found = 0;

    REQUIRE(satPass_prepare(&sat, &tle) == 0);
    satPass_observer(&here, 50000000, 14500000, 300);
    satSearch_begin(&search, &sat, &here, DAY_START, DAY_START + 86400U);

    uint8_t result = SAT_SEARCH_MORE;
    while (result != SAT_SEARCH_END) {
        result = satSearch_step(&search, &pass);
        if (result != SAT_SEARCH_PASS)
            continue;
        REQUIRE(found < 6);
        INFO("pass " << found);
        REQUIRE(near(pass.start, PASSES[found].start));
        REQUIRE(near(pass.end, PASSES[found].end));
        REQUIRE(near(pass.peak, PASSES[found].peak));
        REQUIRE(pass.startAz == PASSES[found].startAz);
        REQUIRE(pass.endAz == PASSES[found].endAz);
        REQUIRE(pass.elevation == PASSES[found].elevation);
        found++;
    }
    REQUIRE(found == 6);

    // Begun in the middle of a pass, its rise is found
    satSearch_begin(&search, &sat, &here, PASSES[2].peak, PASSES[2].end);
    while (satSearch_step(&search, &pass) == SAT_SEARCH_MORE)
        ;
    REQUIRE(near(pass.start, PASSES[2].start));
    REQUIRE(near(pass.end, PASSES[2].end));
}

TEST_CASE("Look angles, range and Doppler shift", "[sat][pass]")
{
    const struct tle tle = elements(ISS_1, ISS_2);
    struct satellite sat;
    struct satObserver here;
    struct satLook look;

    REQUIRE(satPass_prepare(&sat, &tle) == 0);
    satPass_observer(&here, 50000000, 14500000, 300);
    REQUIRE(satPass_look(&sat, &here, DAY_START + 3600U, &look) == 0);
    REQUIRE_THAT(look.azimuth, WithinAbs(291.523, 0.01));
    REQUIRE_THAT(look.elevation, WithinAbs(-31.401, 0.01));
    REQUIRE_THAT(look.range, WithinAbs(7395.63, 0.05));
    REQUIRE_THAT(look.rate, WithinAbs(0.26795, 0.0002));

    // f v / c: it comes, the frequency is higher
    REQUIRE(satPass_doppler(437800000, -6.9f) == 10076);
    REQUIRE(satPass_doppler(145800000, 6.9f) == -3356);
}

static void freshVolume()
{
    char dir[] = "/tmp/satellites_test_XXXXXX";

    REQUIRE(mkdtemp(dir) != nullptr);
    setenv("XDG_STATE_HOME", dir, 1);
    nvm_init();
    if (fs_isMounted())
        REQUIRE(fs_unmount() == 0);
    REQUIRE(fs_format() == 0);
}

static void writeFile(const char *path, const std::string &text)
{
    struct fsFile *file;

    REQUIRE(fs_open(&file, path, FS_O_WRITE | FS_O_CREATE) == 0);
    REQUIRE(fs_write(file, text.data(), text.size()) == (int)text.size());
    REQUIRE(fs_close(file) == 0);
}

TEST_CASE("Element files are read, the newest elements kept", "[sat][list]")
{
    static struct satList list;
    std::string old = ISS_1;
    std::string bad = complete(ISS_2);
    old.replace(20, 3, "200");
    bad[20] = '1';

    freshVolume();
    REQUIRE(satList_load(&list) == -ENOENT);
    REQUIRE(fs_mkdir(SAT_DIR) == 0);
    REQUIRE(satList_load(&list) == 0);
    REQUIRE(list.count == 0);

    writeFile("/sat/a.txt", "ISS (ZARYA)             \r\n" + complete(ISS_1)
                                + "\r\n" + complete(ISS_2) + "\r\n"
                                + complete(REPORT_1) + "\n" + complete(REPORT_2)
                                + "\n");
    writeFile("/sat/b.TLE", "OLD ONE\n" + complete(old) + "\n" + complete(ISS_2)
                                + "\nDAMAGED\n" + complete(ISS_1) + "\n" + bad
                                + "\n");
    writeFile("/sat/notes.csv", complete(ISS_1) + "\n" + complete(ISS_2));

    REQUIRE(satList_load(&list) == 0);
    REQUIRE(list.count == 2);
    REQUIRE(list.skipped == 1);
    REQUIRE(list.left == 0);
    REQUIRE(std::string(list.sat[0].name) == "ISS (ZARYA)");
    REQUIRE_THAT(list.sat[0].epoch, WithinAbs(9860.51782528, 1e-6));
    REQUIRE(std::string(list.sat[1].name) == "88888");
}

TEST_CASE("Following corrects the frequencies in steps", "[sat][track]")
{
    const struct tle tle = elements(ISS_1, ISS_2);
    const uint32_t end = PASSES[2].end;
    struct satObserver here;
    struct satTrackStatus status;
    uint32_t rx = 145800000;
    uint32_t tx = 437800000;

    satPass_observer(&here, 50000000, 14500000, 300);
    REQUIRE_FALSE(satTrack_running());
    satTrack_correct(&rx, &tx);
    REQUIRE(rx == 145800000);

    REQUIRE(satTrack_start(&tle, &here, end) == 0);
    const uint32_t start = PASSES[2].start + 1;

    // Before it rises the frequency stays
    satTrack_update(start - 60, &here, tx, SAT_DOPPLER_BOTH, SAT_DOPPLER_STEP_HZ);
    satTrack_correct(&rx, &tx);
    REQUIRE(rx == 145800000);
    satTrack_update(start - 59, &here, tx, SAT_DOPPLER_OFF, SAT_DOPPLER_STEP_HZ);

    // Off: it is followed, and nothing is changed
    REQUIRE_FALSE(satTrack_update(start, &here, tx, SAT_DOPPLER_OFF, SAT_DOPPLER_STEP_HZ));
    satTrack_correct(&rx, &tx);
    REQUIRE(rx == 145800000);
    REQUIRE(tx == 437800000);
    REQUIRE(satTrack_getStatus(&status));
    REQUIRE_THAT(status.look.rate, WithinAbs(-6.9059, 0.001));

    // It comes: received higher, to be sent lower
    REQUIRE(satTrack_update(start + 1, nullptr, tx, SAT_DOPPLER_RX, SAT_DOPPLER_STEP_HZ));
    satTrack_correct(&rx, &tx);
    REQUIRE(rx == 145800000 + 3359);
    REQUIRE(tx == 437800000);

    REQUIRE(satTrack_update(start + 2, nullptr, tx, SAT_DOPPLER_BOTH, SAT_DOPPLER_STEP_HZ));
    rx = 145800000;
    satTrack_correct(&rx, &tx);
    REQUIRE(rx == 145800000 + 3359);
    REQUIRE(tx < 437800000 - 10000);

    // Over the pass the steps are SAT_DOPPLER_STEP_HZ or a little more
    int changes = 0;
    int32_t last = 0;
    for (uint32_t t = start + 3; t < end; t++) {
        if (!satTrack_update(t, nullptr, 437800000, SAT_DOPPLER_BOTH, SAT_DOPPLER_STEP_HZ))
            continue;
        rx = 437800000;
        tx = 437800000;
        satTrack_correct(&rx, &tx);
        const int32_t shift = (int32_t)(rx - 437800000);
        REQUIRE((int32_t)(437800000 - tx) == shift);
        if (changes > 0)
            REQUIRE(last - shift >= SAT_DOPPLER_STEP_HZ);
        REQUIRE((changes == 0 || last - shift < 2 * SAT_DOPPLER_STEP_HZ));
        last = shift;
        changes++;
    }
    REQUIRE(changes > 25);

    // During a picture they are larger, or wait for its end
    for (const uint8_t picture : { SAT_PICTURE_2K, SAT_PICTURE_HOLD }) {
        int fewer = 0;
        for (uint32_t t = start + 3; t < end; t++) {
            if (satTrack_update(t, nullptr, 145800000, SAT_DOPPLER_RX,
                                satTrack_pictureStep(picture)))
                fewer++;
        }
        // The first one changes from the other mode
        REQUIRE(fewer == ((picture == SAT_PICTURE_2K) ? 4 : 0));
    }
    satTrack_update(end - 1, nullptr, 437800000, SAT_DOPPLER_BOTH,
                    SAT_DOPPLER_STEP_HZ);

    // It never leaves the bands of the radio
    rx = tx = 400000000;
    const hwInfo_t *hw = platform_getHwInfo();
    tx = hw->uhf_minFreq * 1000000U;
    const uint32_t edge = tx;
    REQUIRE(satTrack_running());
    satTrack_correct(&rx, &tx);
    REQUIRE(tx >= edge);

    // After it has set there is none
    REQUIRE(satTrack_update(end + 1, nullptr, 437800000, SAT_DOPPLER_BOTH, SAT_DOPPLER_STEP_HZ));
    REQUIRE_FALSE(satTrack_running());
}
