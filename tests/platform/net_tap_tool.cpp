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
 *                                     [HOSTFILE=/PATH ...]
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
#include <fcntl.h>
#include <getopt.h>
#include <linux/if_tun.h>
#include <net/if.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include "core/fs.h"
#include "core/hostlink.h"
#include "core/netbridge.h"
#include "core/netcard.h"
#include "core/settings.h"
#include "core/state.h"
#include "interfaces/cps_io.h"
#include "interfaces/delays.h"
#include "interfaces/nvmem.h"
#include "rtx/rtx.h"

static constexpr uint32_t OWN_ID = 2307932; ///< The PC is 12.35.55.92.
static constexpr int POLL_MS = 1;           ///< As the USB thread.
static constexpr uint16_t ALL_PAGES = (1U << NET_PAGE_NUM) - 1;
static const uint8_t mac[] = { 0x02, 0x4F, 0x52, 0x54, 0x58, 0x01 };

static void printHelp()
{
    puts("net_tap_tool: the network services of the radio on a TAP device");
    puts("");
    puts("  net_tap_tool -s STATE [-i DEVICE] [-w PASSWORD] [FILE=/PATH ...]");
    puts("");
    puts("  -s STATE     directory for the radio's file system, formatted");
    puts("  -i DEVICE    TAP device to open, default radio0");
    puts("  -w PASSWORD  network password; without one changes are off");
}

static int openTap(const char *name)
{
    struct ifreq request = {};
    const int fd = open("/dev/net/tun", O_RDWR);

    if (fd < 0)
        return -errno;

    request.ifr_flags = IFF_TAP | IFF_NO_PI;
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
    state.settings.netPages = ALL_PAGES;
    state.settings.netChange = (password[0] != '\0');
    snprintf(state.settings.netPassword, sizeof(state.settings.netPassword),
             "%s", password);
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

int main(int argc, char *argv[])
{
    const char *device = "radio0";
    const char *password = "";
    const char *stateDir = nullptr;
    int opt;

    while ((opt = getopt(argc, argv, "s:i:w:")) != -1) {
        if (opt == 's') {
            stateDir = optarg;
        } else if (opt == 'i') {
            device = optarg;
        } else if (opt == 'w') {
            password = optarg;
        } else {
            printHelp();
            return -1;
        }
    }
    if (stateDir == nullptr) {
        printHelp();
        return -1;
    }

    const int tap = openTap(device);
    if (tap < 0) {
        printf("Error: cannot open %s: %s\n", device, strerror(-tap));
        return -1;
    }

    initRadio(stateDir, password);
    for (int i = optind; i < argc; i++) {
        const int ret = copyFile(argv[i]);
        if (ret < 0) {
            printf("Error: cannot copy %s: %s\n", argv[i], strerror(-ret));
            return -1;
        }
    }

    if ((netbridge_start(OWN_ID, mac) < 0) || (hostlink_init() < 0)) {
        puts("Error: cannot start the network");
        return -1;
    }

    puts("Ready");
    fflush(stdout);
    serve(tap);
    return 0;
}
