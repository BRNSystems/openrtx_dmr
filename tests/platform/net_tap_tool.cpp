/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The network services of the radio on a TAP device of the PC: the code that
 * runs on USB Network, against a real TCP stack and real browsers, without a
 * radio. It needs neither root nor a change to the PC's network when it runs
 * in a network namespace of its own; scripts/net_services_check.py does that.
 *
 * Build:   meson compile -C build_linux net_tap_tool
 * Run:     ./build_linux/net_tap_tool -s STATE [-i DEVICE] [-w PASSWORD]
 *                                     [-a LOSS] [-c] [HOSTFILE=/PATH ...]
 *
 * STATE is a directory for the file system of the radio, formatted at the
 * start; the files given are copied to it.
 */

#include <cerrno>
#include <climits>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <string>
#include <thread>
#include <fcntl.h>
#include <getopt.h>
#include <linux/if_tun.h>
#include <net/if.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include "core/aprs_stations.h"
#include "core/browser.h"
#include "core/fs.h"
#include "core/hostlink.h"
#include "core/net_services.h"
#include "core/pocsag_rx.h"
#include "core/net_term.h"
#include "core/netbridge.h"
#include "core/netcard.h"
#include "core/settings.h"
#include "core/state.h"
#include "interfaces/cps_io.h"
#include "interfaces/delays.h"
#include "interfaces/nvmem.h"
#include "rtx/rtx.h"

#include "../unit/air_channel.hpp"

static constexpr uint32_t OWN_ID = 2307932; ///< The PC is 12.35.55.92.
static constexpr int POLL_MS = 1;           ///< As the USB thread.
static constexpr size_t TX_PACKETS = 6;     ///< Of the PC's radio, waiting.
static constexpr uint32_t QUIET_MS = 400;   ///< It listens this long.
static const uint8_t mac[] = { 0x02, 0x4F, 0x52, 0x54, 0x58, 0x01 };

static AirChannel *channel = nullptr;
static bool browsing = false; ///< The browser is open.

extern "C" bool __wrap_rtx_channelQuiet()
{
    return (channel == nullptr) || !channel->busy();
}

static void printHelp()
{
    puts("net_tap_tool: the network services of the radio on a TAP device");
    puts("");
    puts("  net_tap_tool -s STATE [-i DEVICE] [-w PASSWORD] [FILE=/PATH ...]");
    puts("");
    puts("  -s STATE     directory for the radio's file system, formatted");
    puts("  -i DEVICE    TAP device to open, default radio0");
    puts("  -w PASSWORD  network password; without one changes are off");
    puts("  -n ADDRESS   id: 12.ID instead of 10.184.x.y, or the own");
    puts("               address of the PC, as 44.1.2.3/24");
    puts("  -c           read commands for the radio's user: telnet, tcp, udp,");
    puts("               irc HOST[:PORT], chat, web ADDRESS, say TEXT");
    puts("  -g           guests may write in the chat and on the board; and");
    puts("               the pages have something to show");
    puts("  -a LOSS      by radio instead: a TUN device, the radio at the");
    puts("               address of its ID, through a channel with 200 bytes");
    puts("               a second that loses LOSS % of the packets");
}

/*
 * @param flags: IFF_TAP for the cable, IFF_TUN for packets without Ethernet.
 */
static int openTap(const char *name, const short flags)
{
    struct ifreq request = {};
    const int fd = open("/dev/net/tun", O_RDWR);

    if (fd < 0)
        return -errno;

    request.ifr_flags = flags | IFF_NO_PI;
    strncpy(request.ifr_name, name, IFNAMSIZ - 1);
    if (ioctl(fd, TUNSETIFF, &request) < 0) {
        const int ret = -errno;
        close(fd);
        return ret;
    }

    return fd;
}

/*
 * Copy FILE to /PATH of the radio, from "FILE=/PATH".
 */
static int copyFile(const char *arg)
{
    const char *path = strrchr(arg, '=');
    char name[PATH_MAX];
    char data[4096];
    struct fsFile *file;

    if ((path == nullptr) || (path[1] != '/'))
        return -EINVAL;
    snprintf(name, sizeof(name), "%.*s", (int)(path - arg), arg);
    path++;

    FILE *in = fopen(name, "rb");
    if (in == nullptr)
        return -errno;

    for (const char *p = strchr(path + 1, '/'); p != nullptr;
         p = strchr(p + 1, '/')) {
        snprintf(name, sizeof(name), "%.*s", (int)(p - path), path);
        fs_mkdir(name);
    }
    int ret = fs_open(&file, path, FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC);
    size_t len;
    while ((ret >= 0) && ((len = fread(data, 1, sizeof(data), in)) > 0))
        ret = fs_write(file, data, len);
    if (ret >= 0)
        ret = fs_close(file);
    fclose(in);

    return ret;
}

static void initRadio(const char *stateDir, const char *password)
{
    setenv("XDG_STATE_HOME", stateDir, 1);
    nvm_init();
    state_init();
    fs_format();
    fs_mount();
    cps_create(nullptr);
    if (cps_open(nullptr) < 0)
        puts("Error: no codeplug");

    state.channel.mode = OPMODE_FM;
    state.channel.rx_frequency = 433500000;
    state.channel.tx_frequency = 433500000;
    state.settings.netServices = NET_SERVICES_TEST;
    for (uint8_t page = 0; page < NET_PAGE_NUM; page++)
        settings_setNetPage(&state.settings, page, true);
    state.settings.netShell = NET_SHELL_PLAIN;
    state.settings.netChat = 1;
    state.settings.netChange = (password[0] != '\0');
    snprintf(state.settings.netPassword, sizeof(state.settings.netPassword),
             "%s", password);
}

/*
 * Let everyone write, and hear some stations.
 */
static void welcomeGuests()
{
    static const struct {
        const char *callsign;
        const char *comment;
        int32_t latitude;
        int32_t longitude;
    } heard[] = {
        { "OK0AAA-1", "Digipeater", 50087000, 14421000 },
        { "OK0BBB-9", "On the way", 49195000, 16608000 },
        { "OK0CCC-7", "Hiking <3", 49745000, 13377000 },
    };

    state.settings.netWrite = NET_WRITE_EVERYONE;
    state.settings.netAirWrite = NET_WRITE_EVERYONE;
    state.settings.gpsFixed = 1;
    state.settings.gpsFixedLat = 49950000;
    state.settings.gpsFixedLon = 15268000;
    for (const auto &one : heard) {
        struct aprs_station station = {};
        strcpy(station.callsign, one.callsign);
        strcpy(station.comment, one.comment);
        station.latitude = one.latitude;
        station.longitude = one.longitude;
        station.hasPosition = true;
        station.heard = getTick();
        aprsStations_heard(&station);
    }

    struct pocsagPage page = {};
    page.ric = 1234567;
    page.function = 3;
    page.time = state.time;
    strcpy(page.text, "Meeting at 18:00, bring the antenna");
    if (pocsagRx_init() == 0)
        pocsagRx_logPage(&page, POCSAG_COPIES_ALL);
}

/*
 * What the USB thread of the radio does.
 */
static void serve(const int tap)
{
    static uint8_t in[2048];
    static uint8_t out[NETCARD_FRAME_MAX];
    size_t len;

    while (true) {
        struct pollfd wait = { tap, POLLIN, 0 };
        if (poll(&wait, 1, POLL_MS) > 0) {
            const ssize_t got = read(tap, in, sizeof(in));
            if (got <= 0)
                return;
            len = netbridge_fromPc(in, got, out);
            if ((len > 0) && (write(tap, out, len) < 0))
                return;
        }
        while ((len = netbridge_poll(out, getTick())) > 0) {
            if (write(tap, out, len) < 0)
                return;
        }
    }
}

/*
 * A command of the radio's user.
 */
static void command(const std::string &line)
{
    static const char *const kinds[] = { "telnet", "tcp", "udp", "chat",
                                         "irc" };
    const size_t space = line.find(' ');
    const std::string name = line.substr(0, space);
    const std::string rest = (space == std::string::npos) ?
                                 "" :
                                 line.substr(space + 1);
    int ret = -ENOENT;

    if (name == "say") {
        ret = netTerm_say(rest.c_str()) ? 0 : -EAGAIN;
    } else if (name == "web") {
        netTerm_close();
        browser_close();
        ret = browser_open(NET_LINK_USB);
        browsing = (ret == 0);
        if (browsing)
            browser_go(rest.c_str());
    } else {
        for (uint8_t kind = 0; kind < NET_TERM_KINDS; kind++) {
            if (name != kinds[kind])
                continue;
            const struct netTermTarget target = { rest.c_str(), "radio",
                                                  "#test", kind, NET_LINK_USB };
            browser_close();
            browsing = false;
            ret = netTerm_open(&target);
        }
    }
    printf("%s: %d\n", line.c_str(), ret);
}

/*
 * The user interface of the radio: what is on its screen is printed at each
 * change, with the state of the connection.
 */
static void runUser()
{
    std::string line;
    std::string shown;

    while (true) {
        struct pollfd wait = { STDIN_FILENO, POLLIN, 0 };
        char c;
        while ((poll(&wait, 1, 0) > 0) && (read(STDIN_FILENO, &c, 1) == 1)) {
            if (c != '\n') {
                line += c;
                continue;
            }
            command(line);
            line.clear();
        }

        struct browserView page = {};
        struct netTermView term;
        if (browsing) {
            browser_poll(getTick());
            browser_view(&page);
        }
        netTerm_poll(getTick());
        netTerm_view(&term);
        std::string now = term.text;
        now += std::string("[") + term.note + "]\n";
        if (page.state == BROWSER_SHOWN)
            now = std::string(page.page->text) + "\n[Page]\n";
        else if (page.state == BROWSER_FAILED)
            now = std::string("[") + page.note + "]\n";
        else if (page.state == BROWSER_LOADING)
            now = "[Loading]\n";
        if (now != shown) {
            printf("--\n%s", now.c_str());
            fflush(stdout);
        }
        shown = now;
        usleep(10000);
    }
}

/*
 * The radio at the other end of a channel, and on this one the radio of the
 * PC: it queues packets as core/netbridge.c does.
 */
static void serveAir(const int tun, const uint32_t loss)
{
    AirChannel air;
    std::deque<struct dmrDataPacket> waiting;
    uint32_t quietMs = 0;
    bool done = false;

    channel = &air;
    air.loss = loss;
    air.hasThread = true;
    if (hostlink_init() < 0) {
        puts("Error: cannot start the host link");
        return;
    }
    air.heard = [&](const struct dmrDataPacket &pkt) {
        printf("%u radio sends %u bytes\n", AirChannel::now, pkt.len);
        fflush(stdout);
        done = done || (write(tun, pkt.data, pkt.len) < 0);
    };

    while (!done) {
        struct dmrDataPacket pkt = {};
        struct pollfd wait = { tun, POLLIN, 0 };

        if (poll(&wait, 1, AirChannel::STEP_MS) > 0) {
            const ssize_t got = read(tun, pkt.data, sizeof(pkt.data));
            if (got <= 0)
                return;
            pkt.src = OWN_ID + 1;
            pkt.dst = OWN_ID;
            pkt.len = got;
            pkt.sap = DMR_SAP_IP;
            // Of IPv6 the kernel speaks unasked
            if (((pkt.data[0] >> 4) == 4) && (waiting.size() < TX_PACKETS))
                waiting.push_back(pkt);
        }
        while ((int32_t)((uint32_t)getTick() - AirChannel::now) >= 0) {
            air.step();
            quietMs = air.busy() ? 0 : (quietMs + AirChannel::STEP_MS);
            if (!waiting.empty() && (quietMs >= QUIET_MS)
                && air.send(waiting.front())) {
                printf("%u PC sends %u bytes\n", AirChannel::now,
                       waiting.front().len);
                waiting.pop_front();
            }
        }
    }
}

int main(int argc, char *argv[])
{
    int loss = -1;
    bool hasUser = false;
    bool hasGuests = false;
    const char *device = "radio0";
    const char *password = "";
    const char *address = nullptr;
    const char *stateDir = nullptr;
    int opt;

    while ((opt = getopt(argc, argv, "s:i:w:a:n:cg")) != -1) {
        if (opt == 's') {
            stateDir = optarg;
        } else if (opt == 'i') {
            device = optarg;
        } else if (opt == 'w') {
            password = optarg;
        } else if (opt == 'n') {
            address = optarg;
        } else if (opt == 'c') {
            hasUser = true;
        } else if (opt == 'g') {
            hasGuests = true;
        } else if (opt == 'a') {
            loss = atoi(optarg);
        } else {
            printHelp();
            return -1;
        }
    }
    if (stateDir == nullptr) {
        printHelp();
        return -1;
    }

    const int tap = openTap(device, (loss < 0) ? IFF_TAP : IFF_TUN);
    if (tap < 0) {
        printf("Error: cannot open %s: %s\n", device, strerror(-tap));
        return -1;
    }

    initRadio(stateDir, password);
    if (hasGuests)
        welcomeGuests();
    for (int i = optind; i < argc; i++) {
        const int ret = copyFile(argv[i]);
        if (ret < 0) {
            printf("Error: cannot copy %s: %s\n", argv[i], strerror(-ret));
            return -1;
        }
    }

    if (address != nullptr) {
        const bool own = strcmp(address, "id") != 0;
        state.settings.netAddress = own ? NET_ADDRESS_OWN : NET_ADDRESS_ID;
        if (own)
            snprintf(state.settings.netIp, sizeof(state.settings.netIp), "%s",
                     address);
    }
    if (loss >= 0) {
        state.settings.dmr_id = OWN_ID;
        state.settings.netAir = 1;
        state.settings.netAirShare = SCRIPT_TX_50_PERCENT;
        state.settings.netAirErrors = 1;
        state.settings.netAirHostlink = 1;
        state.settings.dmrPingReply = 1;
        state.channel.mode = OPMODE_DMR;
        AirChannel::now = (uint32_t)getTick();
        puts("Ready");
        fflush(stdout);
        serveAir(tap, loss);
        return 0;
    }

    if ((netbridge_start(OWN_ID, mac) < 0) || (hostlink_init() < 0)) {
        puts("Error: cannot start the network");
        return -1;
    }

    puts("Ready");
    fflush(stdout);
    if (hasUser)
        std::thread(runUser).detach();
    serve(tap);
    return 0;
}
