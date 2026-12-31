/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/net_shell.h"
#include "core/channel_text.h"
#include "core/http.h"
#include "core/net_action.h"
#include "core/net_services.h"
#include "core/script_cmd.h"
#include "core/script_guard.h"
#include "core/settings_table.h"
#include "core/sha256.h"
#include "core/state.h"
#include "core/utils.h"
#include "rtx/rtx.h"

#include <errno.h>
#include <string.h>

#define WRONG_MAX 3 ///< Wrong answers before the connection ends.
#define ARGS_MAX 4  ///< Most that a command of the network takes.
#define MS_PER_S 1000

void netShell_answer(const char *password, const char *challenge, char *answer)
{
    static const char label[] = "OpenRTX shell ";
    struct hmacSha256 ctx;
    uint8_t mac[SHA256_BYTES];

    hmacSha256_init(&ctx, password, strlen(password));
    hmacSha256_update(&ctx, label, sizeof(label) - 1);
    hmacSha256_update(&ctx, challenge, NET_SHELL_DIGITS);
    hmacSha256_final(&ctx, mac);
    http_hex(answer, mac, NET_SHELL_DIGITS / 2);
}

bool netShell_isOn(void)
{
    return (state.settings.netShell != NET_SHELL_OFF)
        && (state.settings.netPassword[0] != '\0');
}

/*
 * Whether the password may come as text.
 */
static bool takesPlain(const struct netShellSession *s)
{
    return (state.settings.netShell == NET_SHELL_PLAIN) && !s->air;
}

static void ask(struct netShellSession *s, struct netOutput *out)
{
    const char *prompt = takesPlain(s) ? "Password or answer: " : "Answer: ";
    uint32_t random[NET_SHELL_DIGITS / (2 * sizeof(uint32_t))];

    for (size_t i = 0; i < ARRAY_SIZE(random); i++)
        random[i] = netServices_random();
    http_hex(s->challenge, (const uint8_t *)random, sizeof(random));
    netOutput_line(out, NET_SHELL_GREETING "%s", s->challenge);
    netOutput_put(out, prompt, strlen(prompt));
}

static void prompt(struct netOutput *out)
{
    netOutput_put(out, "> ", 2);
}

void netShell_start(struct netShellSession *s, const bool air,
                    struct netOutput *out)
{
    memset(s, 0x00, sizeof(*s));
    s->air = air;
    ask(s, out);
}

static bool isRight(const struct netShellSession *s, const char *password,
                    const char *line)
{
    char right[NET_SHELL_DIGITS + 1];
    const size_t len = strlen(line);

    if (password[0] == '\0')
        return false;

    netShell_answer(password, s->challenge, right);
    if ((len == NET_SHELL_DIGITS) && sha256_same(line, right, NET_SHELL_DIGITS))
        return true;

    return takesPlain(s) && (len == strlen(password))
        && sha256_same(line, password, len);
}

static bool login(struct netShellSession *s, struct netAuthLimit *limit,
                  const char *line, const uint32_t now, struct netOutput *out)
{
    const struct netPasswords passwords = netAuth_passwords(&state.settings);
    const uint32_t wait = netAuth_wait(limit, now);

    if (wait != 0) {
        netOutput_line(out, "Wait %lu s",
                       (unsigned long)((wait + MS_PER_S - 1) / MS_PER_S));
        return false;
    }
    const bool full = isRight(s, passwords.full, line);
    if (!full && !isRight(s, passwords.read, line)) {
        netAuth_failed(limit, now);
        netOutput_line(out, "Wrong");
        if (++s->wrong == WRONG_MAX)
            return false;
        // Another one: an answer that was overheard is worth nothing
        ask(s, out);
        return true;
    }

    limit->failures = 0;
    strncpy(s->password, full ? passwords.full : passwords.read,
            SETTINGS_NET_PASSWORD_MAX);
    s->readOnly = (full == false);
    s->open = true;
    netOutput_line(out, "Welcome. Try help");
    prompt(out);
    return true;
}

/*
 * Commands
 */

static void status(struct netOutput *out)
{
    const datetime_t t = state.time;

    netOutput_line(out, "Mode %s, RX %lu Hz, TX %lu Hz, %d dBm%s",
                   chtext_modeName(state.channel.mode),
                   (unsigned long)state.channel.rx_frequency,
                   (unsigned long)state.channel.tx_frequency,
                   (int)rtx_getRssi(),
                   rtx_isTransmitting() ? ", transmits" : "");
    netOutput_line(out, "Battery %u mV, %u %%, 20%02u-%02d-%02d %02d:%02d UTC",
                   state.v_bat, state.charge, t.year % 100U, t.month, t.date,
                   t.hour, t.minute);
}

static void help(const struct netShellSession *s, struct netOutput *out)
{
    netOutput_line(out, "status, exit");
    if (s->air)
        return;
    netOutput_line(out, "get SETTING");
    if (s->readOnly)
        return;
    netOutput_line(out, "config set SETTING=VALUE, freq MHZ [TX], mode MODE, "
                        "channel N, squelch -DBM");
    netOutput_line(out, "bandwidth 12.5|25, dmr CC SLOT, scan start|stop, "
                        "dual a|b|on|off");
}

static void showSetting(const char *name, struct netOutput *out)
{
    const uint16_t id = settings_find(name, strlen(name));
    int64_t value;

    if (scriptGuard_settingReadable(id) == false)
        netOutput_line(out, "No such setting");
    else if (settings_getNumber(&state.settings, id, &value) == 0)
        netOutput_line(out, "%s%lu", (value < 0) ? "-" : "",
                       (unsigned long)((value < 0) ? -value : value));
    else
        netOutput_line(out, "%.*s", (int)settings_info(id)->max,
                       (const char *)settings_getData(&state.settings, id));
}

/*
 * Split a line at its spaces: each word is NUL terminated and followed by the
 * next one, as scriptCmd_encode() reads them.
 *
 * @param last: the word that takes the rest of the line.
 * @return the number of words.
 */
static size_t split(char *line, const size_t last)
{
    char *out = line;
    const char *p = line + strspn(line, " ");
    size_t count = 0;

    while (*p != '\0') {
        const size_t len = (++count == last) ? strlen(p) : strcspn(p, " ");
        memmove(out, p, len);
        p += len;
        p += strspn(p, " ");
        // The NUL may be where the next word begins, never past it
        out[len] = '\0';
        out += len + 1;
    }

    return count;
}

static const char *problem(const int error)
{
    switch (error) {
        case 0:
            return "OK";
        case -EACCES:
        case -EPERM:
            return "Not allowed";
        case -EINVAL:
        case -ERANGE:
        case -ENOENT:
            return "Wrong value";
        case -EBUSY:
            return "Busy";
        default:
            return "It failed";
    }
}

static void run(const char *name, const size_t argc, struct netOutput *out)
{
    const char *args = name + strlen(name) + 1;
    const int cmd = scriptCmd_find(name, strlen(name));

    if (cmd < 0)
        netOutput_line(out, "No such command, try help");
    else if (state.settings.netChange == 0)
        netOutput_line(out, "Changes are off in the menu");
    else if (scriptCmd_countOk(cmd, argc) == false)
        netOutput_line(out, "Wrong value");
    else
        netOutput_line(out, "%s", problem(netAction_run(cmd, args, argc)));
}

bool netShell_line(struct netShellSession *s, struct netAuthLimit *limit,
                   char *line, const uint32_t now, struct netOutput *out)
{
    static const char config[] = "config ";

    if (s->open == false)
        return login(s, limit, line, now, out);

    // The value of a setting may have spaces
    line += strspn(line, " ");
    const bool isConfig = (strncmp(line, config, sizeof(config) - 1) == 0);
    const size_t words = split(line, isConfig ? 3 : 0);

    if (words == 0) {
        prompt(out);
        return true;
    }
    if ((strcmp(line, "exit") == 0) || (strcmp(line, "quit") == 0))
        return false;

    if (strcmp(line, "status") == 0)
        status(out);
    else if (strcmp(line, "help") == 0)
        help(s, out);
    else if (s->air)
        netOutput_line(out, "Not by radio");
    else if (words > (ARGS_MAX + 1))
        netOutput_line(out, "Wrong value");
    else if ((strcmp(line, "get") == 0) && (words == 2))
        showSetting(line + sizeof("get"), out);
    else if (s->readOnly)
        netOutput_line(out, "This password only reads");
    else
        run(line, words - 1, out);
    prompt(out);
    return true;
}

bool netShell_valid(const struct netShellSession *s)
{
    const struct netPasswords passwords = netAuth_passwords(&state.settings);
    const char *password = s->readOnly ? passwords.read : passwords.full;

    return netShell_isOn()
        && (!s->open || (strcmp(s->password, password) == 0));
}
