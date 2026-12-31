/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/script_cmd.h"
#include "core/hostlink.h"
#include "core/hostlink_config.h"
#include "core/hostlink_foxhunt.h"
#include "core/hostlink_recorder.h"
#include "core/hostlink_scan.h"
#include "core/hostlink_scope.h"
#include "core/hostlink_xfer.h"
#include "core/rec_file.h"
#include "core/settings_table.h"
#include "core/utils.h"
#include "protocols/data/sms_history.h"
#include "rtx/rtx.h"
#include <errno.h>
#include <string.h>

#define MHZ 1000000U
#define HZ_FROM 100000U ///< A whole number from here is Hz, not MHz.
#define MS_PER_S 1000U
#define PTT_MAX_S 3600U

static const char *const modeNames[] = {
    [OPMODE_FM] = "fm",         [OPMODE_DMR] = "dmr",
    [OPMODE_M17] = "m17",       [OPMODE_RTTY] = "rtty",
    [OPMODE_POCSAG] = "pocsag", [OPMODE_OOK] = "ook",
    [OPMODE_APRS] = "aprs",     [OPMODE_CW] = "cw",
    [OPMODE_SSTV] = "sstv",     [OPMODE_DMR2] = "dmr2",
    [OPMODE_YSF] = "ysf",       [OPMODE_SONDE] = "sonde",
    [OPMODE_NXDN] = "nxdn",     [OPMODE_DSTAR] = "dstar",
    [OPMODE_P25] = "p25",
};

/*
 * Arguments
 */

static const char *nextArg(const char *arg)
{
    return arg + strlen(arg) + 1;
}

static bool same(const char *a, const char *b)
{
    return strcmp(a, b) == 0;
}

/*
 * A number with up to the decimals of scale, a power of ten, times scale.
 */
static int decimal(const char *text, const uint32_t scale, uint32_t *value)
{
    uint64_t number = 0;
    uint32_t unit = scale;
    bool digits = false;
    bool point = false;

    for (; *text != '\0'; text++) {
        if ((*text == '.') && !point) {
            point = true;
            continue;
        }
        if ((*text < '0') || (*text > '9'))
            return -EINVAL;
        digits = true;
        if (point) {
            unit /= 10;
            number += (uint64_t)(*text - '0') * unit;
        } else {
            number = number * 10 + (uint64_t)(*text - '0') * scale;
        }
        if (number > UINT32_MAX)
            return -EINVAL;
    }

    *value = (uint32_t)number;
    return digits ? 0 : -EINVAL;
}

static int whole(const char *text, uint32_t *value)
{
    if (strchr(text, '.') != NULL)
        return -EINVAL;

    return decimal(text, 1, value);
}

static int frequency(const char *text, uint32_t *hz)
{
    if ((whole(text, hz) == 0) && (*hz >= HZ_FROM))
        return 0;

    return decimal(text, MHZ, hz);
}

/*
 * Payload
 */

static void add(struct scriptRequest *r, const uint8_t byte)
{
    r->payload[r->len++] = byte;
}

static void add32(struct scriptRequest *r, const uint32_t value)
{
    putLe32(r->payload + r->len, value);
    r->len += 4;
}

static int addText(struct scriptRequest *r, const char *text)
{
    const size_t len = strlen(text);

    if ((r->len + len) > sizeof(r->payload))
        return -EINVAL;

    memcpy(r->payload + r->len, text, len);
    r->len += len;
    return 0;
}

/*
 * Commands. Each gets the wire command of its table entry already set.
 */

static int encodeNothing(const char *args, const size_t argc,
                         struct scriptRequest *r)
{
    (void)args;
    (void)argc;
    (void)r;
    return 0;
}

static int encodeFreq(const char *args, const size_t argc,
                      struct scriptRequest *r)
{
    uint32_t rx;
    uint32_t tx = 0;

    if (frequency(args, &rx) < 0)
        return -EINVAL;
    if ((argc > 1) && (frequency(nextArg(args), &tx) < 0))
        return -EINVAL;

    add32(r, rx);
    add32(r, tx);
    return 0;
}

static int encodeMode(const char *args, const size_t argc,
                      struct scriptRequest *r)
{
    (void)argc;

    for (uint8_t i = OPMODE_FM; i < ARRAY_SIZE(modeNames); i++) {
        if ((modeNames[i] != NULL) && same(args, modeNames[i])) {
            add(r, i);
            return 0;
        }
    }

    return -EINVAL;
}

static int encodePower(const char *args, const size_t argc,
                       struct scriptRequest *r)
{
    uint32_t mw;
    (void)argc;

    if (whole(args, &mw) < 0)
        return -EINVAL;

    add32(r, mw);
    return 0;
}

static int encodeBandwidth(const char *args, const size_t argc,
                           struct scriptRequest *r)
{
    (void)argc;

    if (!same(args, "12.5") && !same(args, "25"))
        return -EINVAL;

    add(r, same(args, "25") ? BW_25 : BW_12_5);
    return 0;
}

static int encodeSquelch(const char *args, const size_t argc,
                         struct scriptRequest *r)
{
    uint32_t level;
    (void)argc;

    // Always below zero, the sign may not be left out
    if ((args[0] != '-') || (whole(args + 1, &level) < 0) || (level > INT8_MAX))
        return -EINVAL;

    add(r, (uint8_t)(-(int8_t)level));
    return 0;
}

static int encodeDmr(const char *args, const size_t argc,
                     struct scriptRequest *r)
{
    uint32_t cc;
    uint32_t slot;

    if (argc == 3)
        return -EINVAL;

    // Also as rtxctl.py has it: --cc 1 --ts 2
    if (argc == 4) {
        if (!same(args, "--cc"))
            return -EINVAL;
        args = nextArg(args);
        if (!same(nextArg(args), "--ts"))
            return -EINVAL;
    }
    const char *second = nextArg(args);
    if (argc == 4)
        second = nextArg(second);

    if ((whole(args, &cc) < 0) || (whole(second, &slot) < 0) || (cc > UINT8_MAX)
        || (slot > UINT8_MAX))
        return -EINVAL;

    add(r, cc);
    add(r, slot);
    return 0;
}

static int encodeDmrCall(const char *args, const size_t argc,
                         struct scriptRequest *r)
{
    uint8_t kind = HOSTLINK_DMR_TARGET_CONTACT;
    uint32_t id = 0;

    if (argc > 0) {
        kind = HOSTLINK_DMR_TARGET_GROUP;
        if (whole(args, &id) < 0)
            return -EINVAL;
    }
    if (argc > 1) {
        const char *how = nextArg(args);
        if (!same(how, "private") && !same(how, "--private"))
            return -EINVAL;
        kind = HOSTLINK_DMR_TARGET_PRIVATE;
    }

    add(r, kind);
    add32(r, id);
    return 0;
}

static int encodeChannel(const char *args, const size_t argc,
                         struct scriptRequest *r)
{
    uint32_t number;
    (void)argc;

    if ((whole(args, &number) < 0) || (number == 0) || (number > UINT16_MAX))
        return -EINVAL;

    // Numbers start from 1, indices from 0
    number--;
    add(r, number & 0xFF);
    add(r, number >> 8);
    return 0;
}

static int encodeScan(const char *args, const size_t argc,
                      struct scriptRequest *r)
{
    if (same(args, "start") && (argc == 2)) {
        const char *list = nextArg(args);
        if (!same(list, "mem") && !same(list, "vfo"))
            return -EINVAL;
        add(r, HOSTLINK_SCAN_START);
        add(r, same(list, "vfo") ? 1 : 0);
        return 0;
    }
    if (argc != 1)
        return -EINVAL;

    if (same(args, "stop"))
        add(r, HOSTLINK_SCAN_STOP);
    else if (same(args, "delete"))
        add(r, HOSTLINK_SCAN_DELETE);
    else
        return -EINVAL;

    return 0;
}

static int encodeDual(const char *args, const size_t argc,
                      struct scriptRequest *r)
{
    (void)argc;

    if (same(args, "a") || same(args, "b")) {
        add(r, HOSTLINK_DUAL_SELECT);
        add(r, same(args, "b") ? 1 : 0);
        return 0;
    }
    if (same(args, "on") || same(args, "off")) {
        add(r, HOSTLINK_DUAL_ENABLE);
        add(r, same(args, "on") ? 1 : 0);
        return 0;
    }

    return -EINVAL;
}

static int encodeScope(const char *args, const size_t argc,
                       struct scriptRequest *r)
{
    uint32_t center = 0;

    if (same(args, "stop") && (argc == 1)) {
        add(r, HOSTLINK_SCOPE_STOP);
        return 0;
    }
    if (!same(args, "start"))
        return -EINVAL;
    if ((argc > 1) && (frequency(nextArg(args), &center) < 0))
        return -EINVAL;

    add(r, HOSTLINK_SCOPE_START);
    add32(r, center);
    return 0;
}

static int encodeFox(const char *args, const size_t argc,
                     struct scriptRequest *r)
{
    (void)argc;

    if (same(args, "start"))
        add(r, HOSTLINK_FOX_START);
    else if (same(args, "stop"))
        add(r, HOSTLINK_FOX_STOP);
    else
        return -EINVAL;

    return 0;
}

/*
 * A recording: a name is in the recorder's directory.
 */
static int addRecording(struct scriptRequest *r, const char *name)
{
    if (name[0] != '/') {
        const int ret = addText(r, REC_DIR "/");
        if (ret < 0)
            return ret;
    }

    return addText(r, name);
}

static int encodeRec(const char *args, const size_t argc,
                     struct scriptRequest *r)
{
    const char *second = nextArg(args);

    if (same(args, "start")) {
        if ((argc > 1) && !same(second, "--mic"))
            return -EINVAL;
        add(r, HOSTLINK_RECORDER_RECORD);
        add(r, (argc > 1) ? 1 : 0);
        return 0;
    }
    if (argc == 2) {
        if (!same(args, "play") && !same(args, "send"))
            return -EINVAL;
        add(r, same(args, "play") ? HOSTLINK_RECORDER_PLAY :
                                    HOSTLINK_RECORDER_SEND);
        return addRecording(r, second);
    }

    if (same(args, "stop"))
        add(r, HOSTLINK_RECORDER_STOP);
    else if (same(args, "pause"))
        add(r, HOSTLINK_RECORDER_PAUSE);
    else
        return -EINVAL;

    return 0;
}

/*
 * config set NAME=VALUE: no host link command, the setting itself.
 */
static int encodeConfig(const char *args, const size_t argc,
                        struct scriptRequest *r)
{
    const char *pair = nextArg(args);
    const char *equals = strchr(pair, '=');
    (void)argc;

    if (!same(args, "set") || (equals == NULL))
        return -EINVAL;

    r->setting = settings_find(pair, equals - pair);
    r->value = equals + 1;
    return (r->setting < SETTING_COUNT) ? 0 : -ENOENT;
}

static void addTransport(struct scriptRequest *r, const uint8_t transport,
                         const uint32_t to)
{
    add(r, transport);
    add32(r, to);
}

static int textToId(const char *args, struct scriptRequest *r,
                    const uint8_t transport)
{
    uint32_t id;

    if (whole(args, &id) < 0)
        return -EINVAL;

    addTransport(r, transport, id);
    return addText(r, nextArg(args));
}

static int encodeSms(const char *args, const size_t argc,
                     struct scriptRequest *r)
{
    (void)argc;
    return textToId(args, r, SMS_TRANSPORT_DMR);
}

static int encodeRtty(const char *args, const size_t argc,
                      struct scriptRequest *r)
{
    (void)argc;
    return textToId(args, r, SMS_TRANSPORT_RTTY);
}

static int encodePocsag(const char *args, const size_t argc,
                        struct scriptRequest *r)
{
    (void)argc;
    return textToId(args, r, SMS_TRANSPORT_POCSAG);
}

/*
 * The callsign, a NUL, the text.
 */
static int textToCall(const char *args, struct scriptRequest *r,
                      const uint8_t transport)
{
    addTransport(r, transport, 0);
    const int ret = addText(r, args);
    if ((ret < 0) || (r->len == sizeof(r->payload)))
        return -EINVAL;

    add(r, 0);
    return addText(r, nextArg(args));
}

static int encodeAprs(const char *args, const size_t argc,
                      struct scriptRequest *r)
{
    (void)argc;
    return textToCall(args, r, SMS_TRANSPORT_APRS);
}

static int encodeM17(const char *args, const size_t argc,
                     struct scriptRequest *r)
{
    (void)argc;
    return textToCall(args, r, SMS_TRANSPORT_M17);
}

static int encodeCw(const char *args, const size_t argc,
                    struct scriptRequest *r)
{
    (void)argc;
    addTransport(r, SMS_TRANSPORT_CW, 0);
    return addText(r, args);
}

static int encodeHell(const char *args, const size_t argc,
                      struct scriptRequest *r)
{
    (void)argc;
    addTransport(r, SMS_TRANSPORT_HELL, 0);
    return addText(r, args);
}

static int encodeDtmf(const char *args, const size_t argc,
                      struct scriptRequest *r)
{
    (void)argc;
    addTransport(r, SMS_TRANSPORT_DTMF, 0);
    return addText(r, args);
}

static int encodeSelcall(const char *args, const size_t argc,
                         struct scriptRequest *r)
{
    (void)argc;
    addTransport(r, SMS_TRANSPORT_SELCALL, 0);
    return addText(r, args);
}

static int encodePtt(const char *args, const size_t argc,
                     struct scriptRequest *r)
{
    (void)argc;

    if ((decimal(args, MS_PER_S, &r->holdMs) < 0) || (r->holdMs == 0)
        || (r->holdMs > (PTT_MAX_S * MS_PER_S)))
        return -EINVAL;

    add(r, 1);
    return 0;
}

static int encodeSstvSend(const char *args, const size_t argc,
                          struct scriptRequest *r)
{
    (void)argc;
    add(r, HOSTLINK_SSTV_SEND);
    return addText(r, args);
}

static int encodeXferSend(const char *args, const size_t argc,
                          struct scriptRequest *r)
{
    uint32_t id;
    (void)argc;

    if (whole(args, &id) < 0)
        return -EINVAL;

    add(r, HOSTLINK_XFER_SEND);
    add32(r, id);
    return addText(r, nextArg(args));
}

static int encodeXferCancel(const char *args, const size_t argc,
                            struct scriptRequest *r)
{
    (void)args;
    (void)argc;
    add(r, HOSTLINK_XFER_CANCEL);
    return 0;
}

/*
 * Switch to a settings profile, without what it must ask for.
 */
static int encodeProfile(const char *args, const size_t argc,
                         struct scriptRequest *r)
{
    (void)argc;
    add(r, HOSTLINK_CONFIG_PROFILE_LOAD);
    add(r, 0);
    return addText(r, args);
}

static int hexDigit(const char ch)
{
    if ((ch >= '0') && (ch <= '9'))
        return ch - '0';
    if ((ch >= 'a') && (ch <= 'f'))
        return ch - 'a' + 10;
    if ((ch >= 'A') && (ch <= 'F'))
        return ch - 'A' + 10;

    return -EINVAL;
}

/*
 * Bytes in hexadecimal, the command first.
 */
static int encodeRaw(const char *args, const size_t argc,
                     struct scriptRequest *r)
{
    bool first = true;

    for (size_t i = 0; i < argc; i++) {
        const char *p = args;
        args = nextArg(args);
        for (; *p != '\0'; p += 2) {
            const int high = hexDigit(p[0]);
            const int low = (high < 0) ? -EINVAL : hexDigit(p[1]);
            if ((low < 0) || (r->len == sizeof(r->payload)))
                return -EINVAL;
            if (first)
                r->cmd = (high << 4) | low;
            else
                add(r, (high << 4) | low);
            first = false;
        }
    }

    return first ? -EINVAL : 0;
}

static const struct {
    const char *name;
    int (*encode)(const char *args, const size_t argc, struct scriptRequest *r);
    uint8_t cmd;
    uint8_t min; ///< Fewest arguments.
    uint8_t max; ///< Most arguments.
} commands[] = {
    { "ping", encodeNothing, HOSTLINK_CMD_PING, 0, 0 },
    { "freq", encodeFreq, HOSTLINK_CMD_SET_FREQ, 1, 2 },
    { "mode", encodeMode, HOSTLINK_CMD_SET_MODE, 1, 1 },
    { "power", encodePower, HOSTLINK_CMD_SET_POWER, 1, 1 },
    { "bandwidth", encodeBandwidth, HOSTLINK_CMD_SET_BANDWIDTH, 1, 1 },
    { "squelch", encodeSquelch, HOSTLINK_CMD_SET_SQUELCH, 1, 1 },
    { "dmr", encodeDmr, HOSTLINK_CMD_SET_DMR, 2, 4 },
    { "dmr-call", encodeDmrCall, HOSTLINK_CMD_SET_DMR, 0, 2 },
    { "channel", encodeChannel, HOSTLINK_CMD_CHANNEL, 1, 1 },
    { "scan", encodeScan, HOSTLINK_CMD_SCAN, 1, 2 },
    { "dual", encodeDual, HOSTLINK_CMD_DUAL_WATCH, 1, 1 },
    { "scope", encodeScope, HOSTLINK_CMD_SCOPE, 1, 2 },
    { "fox", encodeFox, HOSTLINK_CMD_FOX_HUNT, 1, 1 },
    { "rec", encodeRec, HOSTLINK_CMD_RECORDER, 1, 2 },
    { "config", encodeConfig, 0, 2, 2 },
    { "sms", encodeSms, HOSTLINK_CMD_SEND_SMS, 2, 2 },
    { "rtty", encodeRtty, HOSTLINK_CMD_SEND_SMS, 2, 2 },
    { "pocsag", encodePocsag, HOSTLINK_CMD_SEND_SMS, 2, 2 },
    { "aprs", encodeAprs, HOSTLINK_CMD_SEND_SMS, 2, 2 },
    { "m17", encodeM17, HOSTLINK_CMD_SEND_SMS, 2, 2 },
    { "cw", encodeCw, HOSTLINK_CMD_SEND_SMS, 1, 1 },
    { "hell", encodeHell, HOSTLINK_CMD_SEND_SMS, 1, 1 },
    { "dtmf", encodeDtmf, HOSTLINK_CMD_SEND_SMS, 1, 1 },
    { "selcall", encodeSelcall, HOSTLINK_CMD_SEND_SMS, 1, 1 },
    { "ptt", encodePtt, HOSTLINK_CMD_PTT, 1, 1 },
    { "sstv-send", encodeSstvSend, HOSTLINK_CMD_SSTV, 1, 1 },
    { "xfer-send", encodeXferSend, HOSTLINK_CMD_XFER, 2, 2 },
    { "xfer-cancel", encodeXferCancel, HOSTLINK_CMD_XFER, 0, 0 },
    { "profile", encodeProfile, HOSTLINK_CMD_CONFIG, 1, 1 },
    { "raw", encodeRaw, 0, 1, UINT8_MAX },
};

int scriptCmd_find(const char *name, const size_t len)
{
    for (size_t i = 0; i < ARRAY_SIZE(commands); i++) {
        if ((strncmp(commands[i].name, name, len) == 0)
            && (commands[i].name[len] == '\0'))
            return i;
    }

    return -ENOENT;
}

bool scriptCmd_countOk(const uint8_t cmd, const size_t argc)
{
    return (argc >= commands[cmd].min) && (argc <= commands[cmd].max);
}

int scriptCmd_encode(const uint8_t cmd, const char *args, const size_t argc,
                     struct scriptRequest *request)
{
    request->holdMs = 0;
    request->value = NULL;
    request->len = 0;
    request->cmd = commands[cmd].cmd;

    return commands[cmd].encode(args, argc, request);
}

const char *scriptCmd_modeName(const uint8_t mode)
{
    if ((mode >= ARRAY_SIZE(modeNames)) || (modeNames[mode] == NULL))
        return "";

    return modeNames[mode];
}
