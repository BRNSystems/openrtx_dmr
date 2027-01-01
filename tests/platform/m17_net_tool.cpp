/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * A radio in M17 mode without the hardware: the rtx thread, modulator and
 * demodulator, network services and USB Network of the firmware. Its baseband
 * goes to scripts/m17_air.py, which joins several of them, or one and the real
 * radios around an SDR. See docs/specs/m17-test-net.md.
 *
 * Build:   meson compile -C build_linux m17_net_tool
 * Run:     scripts/m17_net_check.py, or by hand as in the document
 */

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <fcntl.h>
#include <getopt.h>
#include <linux/if_tun.h>
#include <net/if.h>
#include <poll.h>
#include <pthread.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include "core/dmr_net.h"
#include "core/fs.h"
#include "core/hostlink.h"
#include "core/net_services.h"
#include "core/netbridge.h"
#include "core/netcard.h"
#include "core/settings.h"
#include "core/state.h"
#include "emulator.h"
#include "interfaces/audio.h"
#include "interfaces/cps_io.h"
#include "interfaces/delays.h"
#include "interfaces/nvmem.h"
#include "rtx/rtx.h"

#include "AirLink.hpp"

static constexpr int POLL_MS = 1;     ///< As the USB thread.
static constexpr uint32_t UI_MS = 50; ///< A round of the UI thread.
static constexpr int16_t SQUELCH_DBM = -112;
static constexpr uint32_t ID_MAX = 0xFFFFFF;
static const uint8_t mac[] = { 0x02, 0x4F, 0x52, 0x54, 0x58, 0x02 };

/**
 * What the command line asks for.
 */
struct Options {
    const char *stateDir = nullptr;
    const char *tap = nullptr; ///< USB Network on this device.
    const char *callsign = "N0CALL";
    const char *password = "";
    std::string host = "127.0.0.1";
    std::string port = "17017";
    freq_t frequency = 433500000;
    uint32_t id = 0;
    bool services = false;  ///< Its pages are on the air.
    bool confirmed = false; ///< Packets of the PC are confirmed.
    bool txOff = false;
};

static AirLink air;
static pthread_mutex_t rtxMutex = PTHREAD_MUTEX_INITIALIZER;
static rtxStatus_t rtxConfig;

/*
 * The audio devices of the emulator, which are files there
 */

static size_t halfSize(const struct streamCtx *ctx)
{
    return (ctx->bufMode == BUF_CIRC_DOUBLE) ? (ctx->bufSize / 2) :
                                               ctx->bufSize;
}

static int rxStart(const uint8_t instance, const void *config,
                   struct streamCtx *ctx)
{
    (void)instance;
    (void)config;

    if (ctx->running != 0)
        return -EBUSY;
    if (ctx->sampleRate != AirLink::RX_RATE)
        return -ENOTSUP; // The microphone

    air.flush();
    ctx->running = 1;
    return 0;
}

static int rxData(struct streamCtx *ctx, stream_sample_t **buf)
{
    if (ctx->running == 0)
        return -1;

    *buf = ctx->buffer;
    return static_cast<int>(halfSize(ctx));
}

static int rxSync(struct streamCtx *ctx, uint8_t dirty)
{
    (void)dirty;

    if ((ctx->running == 0) || !air.receive(ctx->buffer, halfSize(ctx)))
        return -1;

    emulator_state.RSSI = air.level();
    return 0;
}

static void rxStop(struct streamCtx *ctx)
{
    ctx->running = 0;
}

static int txStart(const uint8_t instance, const void *config,
                   struct streamCtx *ctx)
{
    (void)instance;
    (void)config;

    if (ctx->running != 0)
        return -EBUSY;
    if (ctx->sampleRate != AirLink::TX_RATE)
        return -ENOTSUP;

    ctx->running = 1;
    return 0;
}

static int txSync(struct streamCtx *ctx, uint8_t dirty)
{
    if (ctx->running == 0)
        return -1;

    // The link copies them: one half of the buffer is enough
    if ((dirty != 0) && !air.send(ctx->buffer, halfSize(ctx)))
        return -1;
    return 0;
}

static void txStop(struct streamCtx *ctx)
{
    if (ctx->running != 0)
        air.endTx(false);
    ctx->running = 0;
}

static void txTerminate(struct streamCtx *ctx)
{
    if (ctx->running != 0)
        air.endTx(true);
    ctx->running = 0;
}

extern "C" {
extern const struct audioDriver __wrap_file_source_audio_driver;
extern const struct audioDriver __wrap_file_sink_audio_driver;
const struct audioDriver __wrap_file_source_audio_driver = {
    rxStart, rxData, rxSync, rxStop, rxStop,
};
const struct audioDriver __wrap_file_sink_audio_driver = {
    txStart, rxData, txSync, txStop, txTerminate,
};
}

static void printHelp()
{
    puts("m17_net_tool: a radio in M17 mode, on the channel of m17_air.py");
    puts("");
    puts("  m17_net_tool -s STATE -i ID [-c CALLSIGN] [-t DEVICE] [-S] ...");
    puts("");
    puts("  -s STATE      directory for its file system, formatted");
    puts("  -i ID         its DMR ID: the address 12.ID");
    puts("  -c CALLSIGN   its callsign, default N0CALL");
    puts("  -t DEVICE     USB Network on this TAP device, for the PC");
    puts("  -S            its pages and services can be reached by radio");
    puts("  -w PASSWORD   network password; without one changes are off");
    puts("  -C            packets of the PC are confirmed (own to OpenRTX)");
    puts("  -r            receive only");
    puts("  -f HZ         frequency it believes to be on, default 433500000");
    puts("  -a HOST:PORT  of m17_air.py, default 127.0.0.1:17017");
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

static int initRadio(const Options &options)
{
    setenv("XDG_STATE_HOME", options.stateDir, 1);
    nvm_init();
    state_init();
    fs_format();
    fs_mount();
    cps_create(nullptr);
    const int ret = cps_open(nullptr);
    if (ret < 0)
        return ret;

    settings_t &settings = state.settings;
    state.channel.mode = OPMODE_M17;
    state.channel.rx_frequency = options.frequency;
    state.channel.tx_frequency = options.frequency;
    state.channel.rx_only = options.txOff;
    snprintf(settings.callsign, sizeof(settings.callsign), "%s",
             options.callsign);
    settings.dmr_id = options.id;
    settings.sqlDbm = SQUELCH_DBM;
    settings.dmrPingReply = 1;
    settings.dmrDataAck = 1;
    settings.netAddress = NET_ADDRESS_ID;
    settings.usbNetTx = options.confirmed ? NETBRIDGE_TX_CONFIRMED :
                                            NETBRIDGE_TX_ON;
    settings.netServices = NET_SERVICES_TEST;
    for (uint8_t page = 0; page < NET_PAGE_NUM; page++)
        settings_setNetPage(&settings, page, true);
    settings.netChange = (options.password[0] != '\0');
    snprintf(settings.netPassword, sizeof(settings.netPassword), "%s",
             options.password);
    settings.netAir = options.services ? 1 : 0;
    settings.netAirShare = SCRIPT_TX_50_PERCENT;
    return 0;
}

/*
 * As the UI thread does for the real one.
 */
static void configureRtx()
{
    rtxConfig = rtx_getCurrentStatus();
    rtxConfig.opMode = OPMODE_M17;
    rtxConfig.rxFrequency = state.channel.rx_frequency;
    rtxConfig.txFrequency = state.channel.tx_frequency;
    rtxConfig.txPower = 1000;
    rtxConfig.sqlDbm = state.settings.sqlDbm;
    rtxConfig.m17DeviationHz = state.settings.m17_deviation_hz;
    rtxConfig.m17BusyWait = state.settings.m17BusyWait;
    rtxConfig.m17Speed = state.settings.m17Speed;
    rtxConfig.m17Preamble = state.settings.m17Preamble;
    strncpy(rtxConfig.source_address, state.settings.callsign,
            sizeof(rtxConfig.source_address) - 1);
    state_txInhibits(&rtxConfig, &state.channel);
    rtx_configure(&rtxConfig);
}

static void runRtx()
{
    while (true)
        rtx_task();
}

/*
 * What the USB thread of the radio does.
 */
static void serveUsb(const int tap)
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

static bool parse(int argc, char *argv[], Options &options)
{
    int opt;

    while ((opt = getopt(argc, argv, "s:i:c:t:Sw:Crf:a:")) != -1) {
        const std::string value = (optarg != nullptr) ? optarg : "";
        const size_t colon = value.rfind(':');
        switch (opt) {
            case 's':
                options.stateDir = optarg;
                break;
            case 'i':
                options.id = strtoul(optarg, nullptr, 10);
                break;
            case 'c':
                options.callsign = optarg;
                break;
            case 't':
                options.tap = optarg;
                break;
            case 'S':
                options.services = true;
                break;
            case 'w':
                options.password = optarg;
                break;
            case 'C':
                options.confirmed = true;
                break;
            case 'r':
                options.txOff = true;
                break;
            case 'f':
                options.frequency = strtoul(optarg, nullptr, 10);
                break;
            case 'a':
                if (colon == std::string::npos)
                    return false;
                options.host = value.substr(0, colon);
                options.port = value.substr(colon + 1);
                break;
            default:
                return false;
        }
    }

    return (options.stateDir != nullptr) && (options.id != 0)
        && (options.id <= ID_MAX);
}

int main(int argc, char *argv[])
{
    Options options;
    int tap = -1;

    if (!parse(argc, argv, options)) {
        printHelp();
        return -1;
    }

    if (options.tap != nullptr) {
        tap = openTap(options.tap);
        if (tap < 0) {
            printf("Error: cannot open %s: %s\n", options.tap, strerror(-tap));
            return -1;
        }
    }

    if (initRadio(options) < 0) {
        puts("Error: no codeplug");
        return -1;
    }

    const int ret = air.open(options.host.c_str(), options.port.c_str());
    if (ret < 0) {
        printf("Error: no channel at %s:%s: %s\n", options.host.c_str(),
               options.port.c_str(), strerror(-ret));
        return -1;
    }

    rtx_init(&rtxMutex);
    configureRtx();
    std::thread(runRtx).detach();
    if (((tap >= 0) && (netbridge_start(options.id, mac) < 0))
        || (hostlink_init() < 0)) {
        puts("Error: cannot start the network");
        _exit(1);
    }
    if (tap >= 0)
        std::thread(serveUsb, tap).detach();

    printf("Ready: 12.%u.%u.%u\n", (options.id >> 16) & 0xFF,
           (options.id >> 8) & 0xFF, options.id & 0xFF);
    fflush(stdout);
    // What the UI thread does for the network: it watches for a quiet channel
    while (air.isOpen()) {
        dmrNet_poll(getTick());
        sleepFor(0, UI_MS);
    }

    // The threads run on: no destructors under them
    puts("Error: the channel is gone");
    fflush(stdout);
    _exit(1);
}
