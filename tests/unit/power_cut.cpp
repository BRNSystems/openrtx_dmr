/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <sys/stat.h>
#include <vector>

#include <SDL2/SDL.h>

extern "C" {
#include "core/cps.h"
#include "interfaces/cps_io.h"
}
#include "core/config_file.h"
#include "core/csv_log.h"
#include "core/eventlog.h"
#include "core/fs.h"
#include "core/profile.h"
#include "core/rec_file.h"
#include "core/recorder.h"
#include "core/state.h"
#include "core/text_file.h"
#include "drivers/CPS/cps_io_fs.h"
#include "drivers/NVM/posix_file.h"
#include "interfaces/delays.h"
#include "interfaces/nvmem.h"

/*
 * The power fails at every write and erase of the flash, in each way of
 * enum posixFlashCut, while a file is written. The volume must mount again
 * and hold the old file or the new one (docs/specs/power-cut.md).
 */

static constexpr long OPS_MAX = 5000; ///< More: the operation never ends.
static constexpr const char *MISSING = "(no file)";

static long long clockSkew; ///< Added to getTick(), ms.

extern "C" long long __real_getTick();
extern "C" long long __wrap_getTick()
{
    return __real_getTick() + __atomic_load_n(&clockSkew, __ATOMIC_RELAXED);
}

using Contents = std::map<std::string, std::string>;

static void freshVolume()
{
    static bool opened = false;

    // A test that failed may have left the power off
    posixFlash_cutAfter(-1);
    if (!opened) {
        char dir[] = "/tmp/power_cut_XXXXXX";
        REQUIRE(mkdtemp(dir) != nullptr);
        const std::string home = std::string(dir) + "/OpenRTX";
        REQUIRE(mkdir(home.c_str(), 0700) == 0);
        setenv("XDG_STATE_HOME", dir, 1);
        nvm_init();
        opened = true;
    }

    if (fs_isMounted())
        REQUIRE(fs_unmount() == 0);
    REQUIRE(fs_format() == 0);
}

static std::string readFile(const std::string &path)
{
    struct fsFile *f;
    std::string text;
    char buf[256];
    int n;

    if (fs_open(&f, path.c_str(), FS_O_READ) == -ENOENT)
        return MISSING;
    REQUIRE(f != nullptr);
    while ((n = fs_read(f, buf, sizeof(buf))) > 0)
        text.append(buf, (size_t)n);
    REQUIRE(n == 0);
    REQUIRE(fs_close(f) == 0);

    return text;
}

static void writeFile(const char *path, const std::string &text)
{
    struct fsFile *f;

    REQUIRE(fs_open(&f, path, FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC) == 0);
    REQUIRE(fs_write(f, text.data(), text.size()) == (int)text.size());
    REQUIRE(fs_close(f) == 0);
}

static Contents snapshot(const std::vector<std::string> &paths)
{
    Contents all;

    for (const std::string &path : paths)
        all[path] = readFile(path);

    return all;
}

/*
 * One restart after a cut at the given operation. True if the power was
 * still there at the end.
 */
static bool cutOnce(const long ops, const std::function<void()> &act)
{
    posixFlash_cutAfter(ops);
    act();
    const bool completed = !posixFlash_cutHappened();
    posixFlash_cutAfter(-1);
    REQUIRE(fs_unmount() == 0);
    REQUIRE(fs_mount() == 0);

    return completed;
}

/*
 * Cut the power at every operation of act, which starts from what prepare
 * leaves, and call check after each restart.
 */
static void atEveryStep(const std::function<void()> &prepare,
                        const std::function<void()> &act,
                        const std::function<void(bool completed)> &check)
{
    for (int kind = 0; kind < POSIX_CUT_KINDS; kind++) {
        posixFlash_cutKind(static_cast<enum posixFlashCut>(kind));
        bool completed = false;
        for (long ops = 0; !completed; ops++) {
            INFO("cut kind " << kind << " after " << ops << " operations");
            REQUIRE(ops < OPS_MAX);
            // Also shows that the volume left by the last cut takes writes
            prepare();
            completed = cutOnce(ops, act);
            check(completed);
        }
    }
    posixFlash_cutKind(POSIX_CUT_HALF);
}

/*
 * Each file is the old or the new one after every cut.
 */
static void oldOrNew(const std::vector<std::string> &paths,
                     const std::function<void()> &prepare,
                     const std::function<void()> &act)
{
    prepare();
    const Contents before = snapshot(paths);
    act();
    const Contents after = snapshot(paths);
    REQUIRE((before != after));

    atEveryStep(prepare, act, [&](bool completed) {
        const Contents now = snapshot(paths);
        for (const std::string &path : paths) {
            INFO(path << ": " << now.at(path).size() << " bytes");
            const bool isOld = now.at(path) == before.at(path);
            const bool isNew = now.at(path) == after.at(path);
            REQUIRE((isOld || isNew));
            REQUIRE((!completed || isNew));
        }
    });
}

static settings_t someSettings(const uint8_t brightness)
{
    settings_t s = default_settings;

    s.brightness = brightness;
    return s;
}

TEST_CASE("Power cut: settings.ini", "[powercut]")
{
    const channel_t vfo = cps_getDefaultChannel();

    freshVolume();
    oldOrNew(
        { CONFIG_SETTINGS_PATH },
        [&] {
            const settings_t s = someSettings(10);
            REQUIRE(configFile_save(&s, &vfo, nullptr) == 0);
        },
        [&] {
            const settings_t s = someSettings(90);
            configFile_save(&s, &vfo, nullptr);
        });

    settings_t s = default_settings;
    channel_t read;
    struct textReport report;
    REQUIRE(configFile_load(&s, &read, &report) == 0);
    REQUIRE(report.skipped == 0);
    REQUIRE(s.brightness == 90);
}

TEST_CASE("Power cut: a settings profile", "[powercut]")
{
    freshVolume();
    oldOrNew(
        { std::string(PROFILE_DIR) + "/home" + PROFILE_EXT },
        [] {
            const settings_t s = someSettings(10);
            REQUIRE(profile_save("home", &s) == 0);
        },
        [] {
            const settings_t s = someSettings(90);
            profile_save("home", &s);
        });
}

TEST_CASE("Power cut: a table with lines set aside", "[powercut]")
{
    static constexpr const char *PATH = "/config/table.csv";
    static constexpr const char *TMP = "/config/table.tmp";

    freshVolume();
    REQUIRE(fs_mkdir("/config") == 0);
    oldOrNew(
        { PATH }, [] { writeFile(PATH, "old line\nbad line\n"); },
        [] {
            struct fsFile *file;
            uint16_t skipped = 1;
            if (textFile_create(&file, "/config", TMP) < 0)
                return;
            const int ret = textFile_put(file, "new line\n");
            textFile_commitKeep(file, TMP, PATH, ret, &skipped);
        });
    REQUIRE(readFile("/config/table.csv.bak") == "old line\nbad line\n");
}

/*
 * littlefs moves a file to another directory in two commits; a cut between
 * them hid the directory after the file, "/config" here, from the readers.
 * The power may also fail while the restart finishes the move.
 */
TEST_CASE("Power cut: a copy from the PC put in its place", "[powercut]")
{
    static constexpr const char *UPLOAD = "/.mtp-upload";
    static constexpr const char *PATH = "/music/song.txt";

    freshVolume();
    REQUIRE(fs_mkdir("/config") == 0);
    REQUIRE(fs_mkdir("/music") == 0);
    writeFile("/config/settings.ini", "mine");

    for (long recovery = 0; recovery < 4; recovery++) {
        atEveryStep(
            [] {
                writeFile(PATH, "old");
                writeFile(UPLOAD, "new");
            },
            [&] {
                fs_rename(UPLOAD, PATH);
                if (!posixFlash_cutHappened())
                    return;
                REQUIRE(fs_unmount() == 0);
                posixFlash_cutAfter(recovery);
                REQUIRE(fs_mount() == 0);
                // Nothing left to finish: still a cut for the caller
                if (!posixFlash_cutHappened()) {
                    posixFlash_cutAfter(0);
                    fs_mkdir("/none");
                }
            },
            [](bool) {
                REQUIRE(readFile("/config/settings.ini") == "mine");
                const std::string text = readFile(PATH);
                REQUIRE(((text == "old") || (text == "new")));
            });
    }
}

/*
 * The codeplug
 */

static channel_t someChannel(const char *name)
{
    channel_t channel = cps_getDefaultChannel();

    strncpy(channel.name, name, sizeof(channel.name) - 1);
    return channel;
}

static contact_t someContact(const char *name)
{
    contact_t contact;

    memset(&contact, 0, sizeof(contact));
    strncpy(contact.name, name, sizeof(contact.name) - 1);
    return contact;
}

static bankHdr_t someBank(const char *name, const uint16_t channels)
{
    bankHdr_t bank;

    memset(&bank, 0, sizeof(bank));
    strncpy(bank.name, name, sizeof(bank.name) - 1);
    bank.ch_count = channels;
    return bank;
}

static const uint32_t zoneChannels[8] = { 0, 1, 2, 3, 4, 5, 6, 7 };

static std::string makeCodeplug()
{
    fs_remove(CPS_FS_CODEPLUG);
    REQUIRE(cpsFs_create() == 0);
    for (uint16_t i = 0; i < 12; i++) {
        const channel_t channel = someChannel("Channel");
        REQUIRE(cpsFs_writeChannel(&channel, i) == 0);
        const contact_t contact = someContact("Contact");
        REQUIRE(cpsFs_writeContact(&contact, i) == 0);
    }
    for (uint16_t i = 0; i < 2; i++) {
        const bankHdr_t bank = someBank("Zone", 4);
        REQUIRE(cpsFs_writeBank(&bank, zoneChannels, i) == 0);
    }
    return readFile(CPS_FS_CODEPLUG);
}

static void cutCodeplug(const std::function<void()> &act)
{
    freshVolume();
    const std::string old = makeCodeplug();

    oldOrNew(
        { CPS_FS_CODEPLUG }, [&] { writeFile(CPS_FS_CODEPLUG, old); }, act);
    REQUIRE(cpsFs_check() == 0);
}

TEST_CASE("Power cut: a contact added to the codeplug", "[powercut]")
{
    cutCodeplug([] {
        const contact_t contact = someContact("New");
        cpsFs_writeContact(&contact, 12);
    });
}

TEST_CASE("Power cut: a channel of the codeplug changed", "[powercut]")
{
    cutCodeplug([] {
        const channel_t channel = someChannel("New");
        cpsFs_writeChannel(&channel, 3);
    });
}

TEST_CASE("Power cut: a zone of the codeplug grows", "[powercut]")
{
    cutCodeplug([] {
        const bankHdr_t bank = someBank("New", 8);
        cpsFs_writeBank(&bank, zoneChannels, 0);
    });
}

TEST_CASE("Power cut: a table of the codeplug imported", "[powercut]")
{
    cutCodeplug([] {
        if (cpsFs_beginBatch(CPS_TABLE_CHANNELS) < 0)
            return;
        for (uint16_t i = 2; i < 20; i++) {
            const channel_t channel = someChannel("Imported");
            cpsFs_writeChannel(&channel, i);
        }
        cpsFs_endBatch();
    });
}

/*
 * Logs
 */

static constexpr size_t FILE_RECORDS = 16384 / sizeof(struct eventRecord);

static struct eventRecord event(const uint32_t n)
{
    struct eventRecord rec;

    memset(&rec, 0, sizeof(rec));
    rec.kind = EVENT_RX;
    rec.frequency = n;
    return rec;
}

static std::string eventFile(const uint32_t first, const size_t count)
{
    std::string text;

    for (size_t i = 0; i < count; i++) {
        const struct eventRecord rec = event(first + (uint32_t)i);
        text.append(reinterpret_cast<const char *>(&rec), sizeof(rec));
    }

    return text;
}

static void flushEvents(const uint32_t first)
{
    REQUIRE(eventlog_init() == 0);
    for (uint32_t i = 0; i < 4; i++) {
        const struct eventRecord rec = event(first + i);
        eventlog_append(&rec);
    }
    eventlog_flush();
    eventlog_terminate();
}

TEST_CASE("Power cut: events added to the log", "[powercut]")
{
    freshVolume();
    REQUIRE(fs_mkdir("/log") == 0);
    oldOrNew(
        { EVENTLOG_PATH }, [] { writeFile(EVENTLOG_PATH, eventFile(1, 100)); },
        [] { flushEvents(101); });
}

TEST_CASE("Power cut: a new file of the event log", "[powercut]")
{
    const std::string older = eventFile(1, 100);
    const std::string full = eventFile(101, FILE_RECORDS - 1);

    freshVolume();
    REQUIRE(fs_mkdir("/log") == 0);
    atEveryStep(
        [&] {
            writeFile(EVENTLOG_PATH_OLD, older);
            writeFile(EVENTLOG_PATH, full);
        },
        [] { flushEvents(100 + FILE_RECORDS); },
        [&](bool completed) {
            const std::string old = readFile(EVENTLOG_PATH_OLD);
            const std::string now = readFile(EVENTLOG_PATH);
            if (old == older) {
                REQUIRE_FALSE(completed);
                REQUIRE((now == full));
                return;
            }
            // A new file holds nothing until the first flush is complete
            REQUIRE((old == full));
            const bool isNew = now == eventFile(100 + FILE_RECORDS, 4);
            REQUIRE((isNew || (now == MISSING) || now.empty()));
            REQUIRE((!completed || isNew));
        });
}

TEST_CASE("Power cut: a line added to a CSV log", "[powercut]")
{
    freshVolume();
    REQUIRE(fs_mkdir("/log") == 0);
    oldOrNew(
        { "/log/overs.csv" },
        [] { writeFile("/log/overs.csv", "time,call\n1,OK1ABC\n"); },
        [] { csvLog_append("overs", "time,call\n", "2,OK1XYZ\n"); });
}

/*
 * Recordings
 */

static bool recorderBusy()
{
    struct recorderStatus status;

    recorder_getStatus(&status);
    return (status.state != RECORDER_IDLE)
        || ((status.flags & RECORDER_FLAG_FILE_OPEN) != 0);
}

static void waitRecorder(const bool busy)
{
    for (int i = 0; (i < 200) && (recorderBusy() != busy); i++)
        SDL_Delay(5);
}

static void hear(const size_t frames)
{
    struct recCall call = {};
    uint8_t frame[REC_FRAME_MAX];

    call.mode = OPMODE_FM;
    call.flags = REC_FLAG_TX;
    call.format = REC_FORMAT_ULAW;
    memset(frame, 0x55, sizeof(frame));
    for (size_t i = 0; i < frames; i++)
        recorder_frame(&call, frame);
}

/*
 * Eight frames, a commit, eight more and the end.
 */
static void makeRecording()
{
    REQUIRE(recorder_init() == 0);
    recorder_modeChange(OPMODE_FM);
    REQUIRE(recorder_record(RECORDER_SOURCE_RADIO) == 0);
    hear(8);
    waitRecorder(true);
    __atomic_add_fetch(&clockSkew, 11000, __ATOMIC_RELAXED);
    SDL_Delay(50);
    hear(8);
    recorder_stop();
    SDL_Delay(50);
    waitRecorder(false);
    recorder_terminate();
}

static std::vector<std::string> recordings()
{
    std::vector<std::string> names;
    struct fsDir *dir;
    struct fsInfo info;

    if (fs_dirOpen(&dir, REC_DIR) < 0)
        return names;
    while (fs_dirRead(dir, &info) == 1)
        names.push_back(std::string(REC_DIR "/") + info.name);
    REQUIRE(fs_dirClose(dir) == 0);

    return names;
}

/*
 * Frames of a recording whose header must agree with its size.
 */
static size_t framesOf(const std::string &path)
{
    const std::string text = readFile(path);
    struct recHeader hdr;

    INFO(path << ": " << text.size() << " bytes");
    REQUIRE(recFile_parseHeader(reinterpret_cast<const uint8_t *>(text.data()),
                                text.size(), &hdr)
            == 0);
    REQUIRE(hdr.dataBytes == (text.size() - hdr.headerSize));
    return hdr.dataBytes / recFile_frameSize(hdr.format);
}

TEST_CASE("Power cut: a recording", "[powercut]")
{
    REQUIRE(setenv("SDL_AUDIODRIVER", "dummy", 1) == 0);
    REQUIRE(SDL_Init(SDL_INIT_AUDIO | SDL_INIT_EVENTS) == 0);
    freshVolume();
    state.settings = default_settings;
    state.settings.recAuto = REC_DIR_OFF;
    state.settings.recCommit = 1;

    atEveryStep(
        [] {
            for (const std::string &path : recordings())
                REQUIRE(fs_remove(path.c_str()) == 0);
        },
        makeRecording,
        [](bool completed) {
            // The next start of the radio tidies up
            REQUIRE(recorder_init() == 0);
            SDL_Delay(30);
            recorder_terminate();

            const std::vector<std::string> names = recordings();
            REQUIRE(names.size() <= 1);
            const size_t frames = names.empty() ? 0 : framesOf(names[0]);
            REQUIRE(((frames == 0) || (frames == 8) || (frames == 16)));
            REQUIRE((!completed || (frames == 16)));
        });
    SDL_Quit();
}
