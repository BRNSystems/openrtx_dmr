/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/http_server.h"
#include "core/http_script.h"
#include "core/net_address.h"
#include "core/fs.h"
#include "core/net_guard.h"
#include "core/netcard.h"
#include "core/sha256.h"
#include "core/state.h"
#include "core/utils.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define REQUEST_MS 10000 ///< For the whole request.
#define REQUEST_AIR_MS 120000
#define AIR_ROWS 8 ///< Rows of a list by radio.
#define OWN_PATH "/radio/"
#define LOGIN_PATH "/radio/login"
#define INDEX_FILE "index.html"
#define SCRIPT_TYPE ".rtx"
#define DECIMAL 10

enum httpState {
    HTTP_IDLE = 0, ///< Nothing to do for this connection.
    HTTP_REQUEST,  ///< Waiting for the request line.
    HTTP_HEADERS,
    HTTP_FORM,
    HTTP_DECIDE, ///< The request is complete.
    HTTP_SEND,
};

enum httpMethod {
    HTTP_GET = 0,
    HTTP_HEAD,
    HTTP_POST,
};

enum httpContent {
    CONTENT_NOTE = 0, ///< The status in words.
    CONTENT_PAGE,     ///< Rows of a route.
    CONTENT_FILE,
    CONTENT_SCRIPT,   ///< Written by a script.
    CONTENT_FAILED,   ///< The script that does not compile.
    CONTENT_REDIRECT, ///< To the page after a form, or to a directory.
};

static const char *const methodNames[] = { "GET", "HEAD", "POST" };

/**
 * What a status is in words.
 */
struct httpReason {
    uint16_t status;
    const char *reason;
    const char *text; ///< For who reads it.
};

static const struct httpReason reasons[] = {
    { 200, "OK", "" },
    { 303, "See Other", "" },
    { 400, "Bad Request", "The radio does not understand this." },
    { 401, "Unauthorized", "The network password is needed." },
    { 403, "Forbidden", "This is not allowed over the network." },
    { 404, "Not Found", "There is no such page." },
    { 405, "Method Not Allowed", "This page takes no form." },
    { 409, "Conflict",
      "The file has changed meanwhile. Go back, copy your text, load it "
      "again." },
    { 413, "Content Too Large", "The form is too long." },
    { 414, "URI Too Long", "The address is too long." },
    { 421, "Misdirected Request", "Use the address of the radio." },
    { 429, "Too Many Requests", "Too soon, wait a little." },
    { 431, "Request Header Fields Too Large", "The address is too long." },
    { 500, "Internal Server Error", "It did not work." },
    { 501, "Not Implemented", "The radio cannot do this." },
    { 503, "Service Unavailable", "The radio is busy, try again." },
};

static const struct httpReason *findReason(const uint16_t status)
{
    size_t i = 0;

    while ((i < (ARRAY_SIZE(reasons) - 1)) && (reasons[i].status != status))
        i++;

    return &reasons[i];
}

static void makeToken(char *token, uint32_t (*random)(void))
{
    const unsigned long high = random();
    const unsigned long low = random();

    sniprintf(token, HTTP_TOKEN_SIZE, "%08lx%08lx", high, low);
}

void httpServer_init(struct httpServer *h, uint32_t (*random)(void),
                     const uint32_t ip, const bool air)
{
    memset(h, 0x00, sizeof(*h));
    h->air = air;
    h->ip = ip;
    httpAuth_init(&h->auth, random);
    makeToken(h->token, random);
    makeToken(h->guest, random);
}

void httpServer_drop(struct httpServer *h, const size_t index)
{
    free(h->conns[index].form);
    h->conns[index].form = NULL;

    if (h->scriptOf != &h->conns[index])
        return;

    scriptPage_free(h->script);
    h->script = NULL;
    h->scriptOf = NULL;
}

static bool hasPassword(void)
{
    return state.settings.netPassword[0] != '\0';
}

/*
 * Whether the settings allow changes on this network.
 */
static bool changesOn(const struct httpServer *h)
{
    return (state.settings.netChange != 0)
        && ((h->air == false) || (state.settings.netAirChange != 0));
}

/*
 * Whether who asks proved the password.
 */
static bool isOwner(const struct httpConn *hc)
{
    return hasPassword() && (hc->auth == HTTP_AUTH_OK);
}

/*
 * Whether the request may change something.
 */
static bool mayChange(const struct httpServer *h, const struct httpConn *hc)
{
    return isOwner(hc) && changesOn(h);
}

/*
 * Reading the request
 */

/*
 * Whether a text is the radio's address, with the port or without, up to an
 * end character. By radio the PC of the other station may know another one.
 */
static bool isOwnHost(const struct httpServer *h, const char *text,
                      const char *ends)
{
    static const char port[] = ":80";
    uint32_t ip;

    text = netAddress_read(text, &ip);
    if (text == NULL)
        return false;
    if ((ip != h->ip)
        && ((h->air == false)
            || (netAddress_isOwn(ip, h->ip - NETCARD_IP(0), state.settings.netIp)
                == false)))
        return false;
    if (strncmp(text, port, sizeof(port) - 1) == 0)
        text += sizeof(port) - 1;

    return (*text == '\0') || (strchr(ends, *text) != NULL);
}

static bool isOwnOrigin(const struct httpServer *h, const char *text)
{
    static const char scheme[] = "http://";

    return (strncasecmp(text, scheme, sizeof(scheme) - 1) == 0)
        && isOwnHost(h, text + sizeof(scheme) - 1, "/");
}

static void refuse(struct httpConn *hc, const uint16_t status)
{
    hc->status = status;
    hc->state = HTTP_DECIDE;
}

static void readRequestLine(struct httpConn *hc, char *line)
{
    // Empty lines before it are no harm, RFC 9112, 2.2
    if (line[0] == '\0')
        return;

    char *target = strchr(line, ' ');
    char *version = (target != NULL) ? strchr(target + 1, ' ') : NULL;
    if (version == NULL) {
        refuse(hc, 400);
        return;
    }
    *target++ = '\0';
    *version++ = '\0';

    const size_t len = strlen(target);
    if (len > HTTP_TARGET_MAX) {
        refuse(hc, 414);
        return;
    }
    if ((target[0] != '/') || (strncmp(version, "HTTP/1.", 7) != 0)) {
        refuse(hc, 400);
        return;
    }

    hc->method = 0;
    while ((hc->method < ARRAY_SIZE(methodNames))
           && (strcmp(line, methodNames[hc->method]) != 0))
        hc->method++;
    if (hc->method == ARRAY_SIZE(methodNames)) {
        hc->method = HTTP_GET;
        refuse(hc, 501);
        return;
    }

    memcpy(hc->target, target, len + 1);
    hc->state = HTTP_HEADERS;
}

static void readLength(struct httpConn *hc, const char *value)
{
    char *end;
    const unsigned long len = strtoul(value, &end, DECIMAL);

    if ((value[0] < '0') || (value[0] > '9') || (*end != '\0'))
        refuse(hc, 400);
    else if (len > HTTP_EDIT_MAX)
        refuse(hc, 413);
    else
        hc->bodyLen = len;
}

/*
 * A long form is one of the editor, and kept only for who may save: of
 * others it is read and dropped, as the answer may be to log in first.
 */
static void expectForm(const struct httpServer *h, struct httpConn *hc)
{
    static const char editor[] = OWN_PATH "edit?";

    hc->state = (hc->bodyLen > 0) ? HTTP_FORM : HTTP_DECIDE;
    if (hc->bodyLen <= HTTP_FORM_MAX)
        return;
    if (h->air || (strncmp(hc->target, editor, sizeof(editor) - 1) != 0)) {
        refuse(hc, 413);
        return;
    }
    if ((mayChange(h, hc) == false) || (state.settings.netEdit == 0))
        return;

    // One at a time: the memory is small
    for (size_t i = 0; i < ARRAY_SIZE(h->conns); i++) {
        if (h->conns[i].form != NULL) {
            refuse(hc, 503);
            return;
        }
    }
    hc->form = malloc(hc->bodyLen);
    if (hc->form == NULL)
        refuse(hc, 503);
}

/*
 * Take the next part of a long form.
 */
static void readForm(struct httpConn *hc, struct tcpConn *c)
{
    const size_t left = hc->bodyLen - hc->formLen;
    const size_t received = tcp_received(c);
    const size_t len = (received < left) ? received : left;

    if (hc->form != NULL)
        memcpy(hc->form + hc->formLen, c->buf, len);
    hc->formLen += len;
    tcp_consume(c, len);
    if (hc->formLen < hc->bodyLen)
        return;

    // One that was dropped has no token
    if (hc->form == NULL)
        hc->bodyLen = 0;
    hc->state = HTTP_DECIDE;
}

static void readHeader(struct httpServer *h, struct httpConn *hc, char *line,
                       const uint32_t now)
{
    char *value;

    if (line[0] == '\0') {
        expectForm(h, hc);
        return;
    }

    if ((value = http_header(line, "Host")) != NULL) {
        hc->hostOk = isOwnHost(h, value, "");
    } else if (((value = http_header(line, "Origin")) != NULL)
               || ((value = http_header(line, "Referer")) != NULL)) {
        hc->originBad |= (isOwnOrigin(h, value) == false);
    } else if ((value = http_header(line, "Content-Length")) != NULL) {
        readLength(hc, value);
    } else if (http_header(line, "Transfer-Encoding") != NULL) {
        refuse(hc, 501);
    } else if (((value = http_header(line, "Authorization")) != NULL)
               && hasPassword()) {
        const struct netPasswords passwords =
            netAuth_passwords(&state.settings);
        hc->auth = httpAuth_check(&h->auth, &passwords, methodNames[hc->method],
                                  hc->target, value, now);
    }
}

/*
 * A line longer than the buffer: it is no line we need, but for two.
 */
static void skipLine(struct httpConn *hc, struct tcpConn *c)
{
    static const char important[] = "Authorization";

    if (hc->state == HTTP_REQUEST)
        refuse(hc, 414);
    else if ((hc->skipping == 0)
             && (strncasecmp((char *)c->buf, important, sizeof(important) - 1)
                 == 0))
        refuse(hc, 431);

    hc->skipping = 1;
    tcp_consume(c, tcp_received(c));
}

/*
 * Take what came of a request, line by line. Under the lock.
 */
static void readRequest(struct httpServer *h, struct httpConn *hc,
                        struct tcpConn *c, const uint32_t now)
{
    while ((hc->state == HTTP_REQUEST) || (hc->state == HTTP_HEADERS)) {
        const size_t len = tcp_received(c);
        uint8_t *end = (uint8_t *)memchr(c->buf, '\n', len);

        if (end == NULL) {
            if (len < TCP_BLOCK)
                return;
            skipLine(hc, c);
            continue;
        }

        const size_t lineLen = end - c->buf;
        size_t textLen = lineLen;
        if ((lineLen > 0) && (c->buf[lineLen - 1] == '\r'))
            textLen--;
        c->buf[textLen] = '\0';

        if (hc->skipping)
            hc->skipping = 0;
        else if (strlen((char *)c->buf) != textLen)
            refuse(hc, 400);
        else if (hc->state == HTTP_REQUEST)
            readRequestLine(hc, (char *)c->buf);
        else
            readHeader(h, hc, (char *)c->buf, now);
        tcp_consume(c, lineLen + 1);
    }

    if ((hc->state == HTTP_FORM) && (hc->bodyLen > HTTP_FORM_MAX))
        readForm(hc, c);
    else if ((hc->state == HTTP_FORM) && (tcp_received(c) >= hc->bodyLen))
        hc->state = HTTP_DECIDE;
}

/*
 * Deciding
 */

/*
 * Whether who asks gets what needs the password.
 */
static bool isFull(const struct httpConn *hc)
{
    return (hasPassword() == false) || (hc->auth == HTTP_AUTH_OK)
        || (hc->auth == HTTP_AUTH_READ);
}

/*
 * Who may write in the chat and on the board on this network, enum netWrite.
 */
static uint8_t writeLevel(const struct httpServer *h)
{
    return h->air ? state.settings.netAirWrite : state.settings.netWrite;
}

/*
 * Whether a form has the token of the pages of who sent it.
 */
static bool tokenOk(const struct httpServer *h, const struct httpConn *hc,
                    const char *form)
{
    const char *right = isOwner(hc) ? h->token : h->guest;
    char token[HTTP_TOKEN_SIZE];

    return (http_formValue(form, hc->bodyLen, "t", token, sizeof(token))
            == (HTTP_TOKEN_SIZE - 1))
        && sha256_same(token, right, HTTP_TOKEN_SIZE - 1);
}

/*
 * Whether forms of this request are taken: 0 or the status that says no.
 */
static uint16_t checkForm(const struct httpServer *h, const struct httpConn *hc,
                          const char *form)
{
    if ((hasPassword() == false) || (changesOn(h) == false) || hc->originBad)
        return 403;
    if (isOwner(hc) == false)
        return 401;

    return tokenOk(h, hc, form) ? 0 : 403;
}

/*
 * The same for the chat and the board, where guests may write if the
 * setting says so.
 */
static uint16_t checkGuest(const struct httpServer *h,
                           const struct httpConn *hc, const char *form)
{
    const uint8_t level = writeLevel(h);

    if ((level == NET_WRITE_OFF) || hc->originBad)
        return 403;
    if ((level == NET_WRITE_PASSWORD) && (hasPassword() == false))
        return 403;
    if ((level == NET_WRITE_PASSWORD) && (isOwner(hc) == false))
        return 401;

    return tokenOk(h, hc, form) ? 0 : 403;
}

static uint16_t errorStatus(const int error)
{
    switch (error) {
        case 0:
            return 200;
        case -EINVAL:
        case -ERANGE:
        case -ENOENT:
            return 400;
        case -EACCES:
        case -EPERM:
            return 403;
        case -EEXIST:
            return 409;
        case -EAGAIN:
            return 429;
        case -EBUSY:
            return 503;
        case -ENOTSUP:
            return 501;
        default:
            return 500;
    }
}

/*
 * The path on the volume of a request for a file or a directory.
 */
static bool volumePath(const struct httpConn *hc, char *path)
{
    const char *root = HTTP_ROOT "/";
    const char *rest = hc->target + 1;
    char joined[FS_PATH_MAX + 1];

    if (hc->route != NULL) {
        root = hc->route->root;
        rest = hc->target + sizeof(OWN_PATH) - 1 + strlen(hc->route->path);
    }

    const char *slash = ((hc->route != NULL)
                         && ((root[0] == '\0') || (rest[0] != '\0'))) ?
                            "/" :
                            "";
    const int len = sniprintf(joined, sizeof(joined), "%s%s%s", root, slash,
                              rest);
    if ((len < 0) || (len >= (int)sizeof(joined))
        || (netGuard_pathOk(joined) == false))
        return false;

    memcpy(path, joined, len + 1);
    return true;
}

/*
 * A file, a list of a directory or, without its "/" at the end, the way to
 * it.
 */
static uint16_t decideFile(struct httpConn *hc)
{
    char path[FS_PATH_MAX + 1];
    struct fsInfo info;

    if (volumePath(hc, path) == false)
        return 404;

    const size_t len = strlen(path);
    const bool isList = (hc->target[strlen(hc->target) - 1] == '/');
    if ((len > 1) && (path[len - 1] == '/'))
        path[len - 1] = '\0';

    if (fs_stat(path, &info) < 0)
        return 404;
    if (info.type == FS_TYPE_DIR) {
        if ((hc->route == NULL) || (hc->route->row == NULL))
            return 404;
        hc->content = isList ? CONTENT_PAGE : CONTENT_REDIRECT;
        return isList ? 200 : 303;
    }
    if (isList)
        return 404;

    hc->content = CONTENT_FILE;
    hc->size = info.size;
    return 200;
}

/*
 * What the rows of a page need to know, but for its path.
 */
static struct httpPage describe(const struct httpServer *h,
                                const struct httpConn *hc, const uint32_t now)
{
    const uint8_t level = writeLevel(h);
    const bool owner = isOwner(hc);

    return (struct httpPage){
        .route = hc->route,
        .path = "",
        .query = hc->target + hc->query,
        .token = owner ? h->token : h->guest,
        .cursor = hc->cursor,
        .number = hc->number,
        .since = hc->since,
        .now = now,
        .air = h->air,
        .full = isFull(hc),
        .changes = mayChange(h, hc),
        .owner = owner,
        .writes = (level == NET_WRITE_EVERYONE)
               || ((level == NET_WRITE_PASSWORD) && owner),
    };
}

/*
 * A page a script writes. The form or the query is still to be read.
 */
static uint16_t decideScript(struct httpServer *h, struct httpConn *hc,
                             const char *form, const uint32_t now)
{
    char path[FS_PATH_MAX + 1];
    const char *query = hc->target + hc->query;
    const bool isPost = (hc->method == HTTP_POST);

    if (httpPages_allowed(NET_PAGE_RUN) == false)
        return 404;
    if (hasPassword() == false)
        return 403;
    if (isFull(hc) == false)
        return 401;

    const uint16_t refused = isPost ? checkForm(h, hc, form) : 0;
    if (refused != 0)
        return refused;
    const uint16_t status = decideFile(hc);
    if (status != 200)
        return status;

    hc->content = CONTENT_SCRIPT;
    if (hc->method == HTTP_HEAD)
        return 200;
    if (h->script != NULL)
        return 503;

    const struct scriptPageRequest request = {
        .form = isPost ? form : query,
        .token = isOwner(hc) ? h->token : h->guest,
        .len = isPost ? hc->bodyLen : strlen(query),
        .changes = isPost && mayChange(h, hc),
    };
    memset(&h->scriptError, 0x00, sizeof(h->scriptError));
    volumePath(hc, path);
    const int ret = scriptPage_start(&h->script, path, &request, now,
                                     &h->scriptError);
    if (ret == 0) {
        h->scriptOf = hc;
        return 200;
    }

    hc->content = CONTENT_FAILED;
    return (ret == -ENOMEM) ? 503 : 500;
}

static bool isScript(const char *path)
{
    const char *type = strrchr(path, '.');

    return (type != NULL) && (strcasecmp(type, SCRIPT_TYPE) == 0);
}

/*
 * A page of the user's: a file of /www, of a directory its index.html.
 */
static uint16_t decideOwn(struct httpConn *hc)
{
    const size_t len = strlen(hc->target);

    if (httpPages_allowed(NET_PAGE_WWW) == false)
        return 404;
    if (isFull(hc) == false)
        return 401;

    if (hc->target[len - 1] != '/')
        return decideFile(hc);
    if ((len + sizeof(INDEX_FILE)) > sizeof(hc->target))
        return 404;

    memcpy(hc->target + len, INDEX_FILE, sizeof(INDEX_FILE));
    const uint16_t status = decideFile(hc);
    // For the page of the radio in its place
    if (status == 404)
        hc->target[len] = '\0';
    return status;
}

/*
 * Whether the query has NAME=1.
 */
static bool isSet(const struct httpConn *hc, const char *name)
{
    const char *query = hc->target + hc->query;
    char value[2];

    return (http_formValue(query, strlen(query), name, value, sizeof(value))
            == 1)
        && (value[0] == '1');
}

static uint16_t decideRoute(struct httpServer *h, struct httpConn *hc,
                            const char *form, const uint32_t now)
{
    const struct httpRoute *route = hc->route;

    if ((route == NULL) || (httpPages_allowed(route->item) == false))
        return 404;
    if (route->edits && (h->air || (state.settings.netEdit == 0)))
        return 404;
    if (route->isPrivate && (hasPassword() == false))
        return 403;
    const bool isOpen = (route->item == NET_PAGE_NUM)
                     || (route->guests
                         && (writeLevel(h) == NET_WRITE_EVERYONE));
    // Who has a password can be asked for it also where guests are let in
    if ((!isOpen || isSet(hc, "l")) && (isFull(hc) == false))
        return 401;

    if (hc->method == HTTP_POST) {
        if (route->posts == false)
            return 405;
        const uint16_t refused = route->guests ? checkGuest(h, hc, form) :
                                                 checkForm(h, hc, form);
        if (refused != 0)
            return refused;
        const struct httpPage page = describe(h, hc, now);
        const int ret = httpPages_post(&page, form, hc->bodyLen);
        if (ret < 0)
            return errorStatus(ret);
        hc->content = CONTENT_REDIRECT;
        return 303;
    }

    hc->content = CONTENT_PAGE;
    if ((route->root != NULL)
        && ((route->row == NULL)
            || (strcmp(hc->target + sizeof(OWN_PATH) - 1, route->path) != 0)))
        return decideFile(hc);

    return 200;
}

/*
 * Whether the target, before it is decoded, can be a path: then it is one.
 */
static bool decodeTarget(struct httpConn *hc)
{
    const size_t len = strcspn(hc->target, "?");
    const bool hasQuery = (hc->target[len] == '?');

    hc->query = hasQuery ? (len + 1) : strlen(hc->target);
    if (http_decode(hc->target, len + 1, hc->target, len, false) < 0)
        return false;
    // The decoded path is shorter, or its NUL is where the '?' was
    return true;
}

/*
 * Whether it is the page people come to: the status, or the user's own one.
 */
static bool isFirstPage(const struct httpConn *hc)
{
    return (hc->route == httpPages_status())
        || (strcmp(hc->target, "/" INDEX_FILE) == 0);
}

static void decide(struct httpServer *h, struct httpConn *hc, const char *form,
                   const uint32_t now)
{
    char number[12];

    hc->content = CONTENT_NOTE;
    if (hc->status != 0)
        return;

    hc->status = 400;
    if (decodeTarget(hc) == false)
        return;
    const char *query = hc->target + hc->query;
    http_formValue(query, strlen(query), "n", number, sizeof(number));
    hc->first = strtoul(number, NULL, DECIMAL);
    hc->rowsOnly = isSet(hc, "f");

    if (hc->hostOk == 0) {
        hc->status = 421;
        return;
    }
    if (hc->auth == HTTP_AUTH_WAIT) {
        hc->status = 429;
        return;
    }
    if ((hc->auth == HTTP_AUTH_WRONG) || (hc->auth == HTTP_AUTH_STALE)) {
        hc->status = 401;
        return;
    }

    if (strcmp(hc->target, LOGIN_PATH) == 0) {
        hc->content = isFull(hc) ? CONTENT_REDIRECT : CONTENT_NOTE;
        hc->status = isFull(hc) ? 303 : 401;
        hc->route = httpPages_status();
        return;
    }

    if (strncmp(hc->target, OWN_PATH, sizeof(OWN_PATH) - 1) == 0) {
        hc->route = httpPages_find(hc->target + sizeof(OWN_PATH) - 1);
        hc->status = decideRoute(h, hc, form, now);
    } else if (isScript(hc->target)) {
        hc->status = decideScript(h, hc, form, now);
    } else if (hc->method == HTTP_POST) {
        hc->status = 405;
    } else {
        hc->status = decideOwn(hc);
        if ((hc->status == 404) && (hc->target[1] == '\0')) {
            hc->route = httpPages_status();
            hc->content = CONTENT_PAGE;
            hc->status = 200;
        }
    }
    if ((hc->status >= 400) && (hc->content != CONTENT_FAILED))
        hc->content = CONTENT_NOTE;

    if ((hc->route != NULL) && hc->route->ownQuery)
        hc->first = 0;
    if ((hc->status == 200) && (hc->method == HTTP_GET) && !hc->rowsOnly
        && isFirstPage(hc))
        httpPages_visit();
}

/*
 * Answering
 */

/*
 * By radio the pages have no scripts: they would ask on and on.
 */
static bool hasScript(const struct httpServer *h, const struct httpRoute *route)
{
    return (h->air == false) && (route->script != HTTP_SCRIPT_NONE);
}

static const char *contentType(const struct httpConn *hc)
{
    static const char *const types[][2] = {
        { ".html", "text/html; charset=utf-8" },
        { ".htm", "text/html; charset=utf-8" },
        { ".css", "text/css; charset=utf-8" },
        { ".js", "text/javascript; charset=utf-8" },
        { ".txt", "text/plain; charset=utf-8" },
        { ".json", "application/json" },
        { ".png", "image/png" },
        { ".bmp", "image/bmp" },
        { ".wav", "audio/wav" },
    };

    if ((hc->content == CONTENT_PAGE) && hc->route->isJson)
        return "application/json";
    if ((hc->content == CONTENT_PAGE) && hc->route->isText)
        return "text/plain; charset=utf-8";
    if (hc->content != CONTENT_FILE)
        return types[0][1];

    const char *type = strrchr(hc->target, '.');
    for (size_t i = 0; (type != NULL) && (i < ARRAY_SIZE(types)); i++) {
        if (strcasecmp(type, types[i][0]) == 0)
            return types[i][1];
    }

    return "application/octet-stream";
}

static void putChallenge(struct httpServer *h, const struct httpConn *hc,
                         const uint32_t now, struct httpText *t)
{
    char nonce[HTTP_NONCE_SIZE];

    httpAuth_nonce(&h->auth, now, nonce);
    http_printf(t,
                "WWW-Authenticate: Digest realm=\"" HTTP_REALM "\", "
                "qop=\"auth\", algorithm=SHA-256, nonce=\"%s\"%s\r\n",
                nonce, (hc->auth == HTTP_AUTH_STALE) ? ", stale=true" : "");
}

static bool isPlain(const char *text)
{
    while ((*text > ' ') && (*text <= '~'))
        text++;

    return *text == '\0';
}

/*
 * What the browser may do with an answer of the radio: also where a script
 * writes a value in a wrong place no code runs.
 */
static void putPolicy(const struct httpServer *h, const struct httpConn *hc,
                      struct httpText *t)
{
    const bool isPage = (hc->content == CONTENT_PAGE);

    http_printf(t, "Content-Security-Policy: default-src %s; ",
                (hc->content == CONTENT_SCRIPT) ? "'self'" : "'none'");
    // The same for pages without a style, in fewer bytes
    if (h->air == false)
        http_put(t, "style-src 'self' 'unsafe-inline'; base-uri 'none'; ");
    if (isPage && hasScript(h, hc->route))
        http_printf(t, "connect-src 'self'; script-src 'sha256-%s'; ",
                    httpScript_hash(hc->route->script));
    if (isPage && hc->route->images)
        http_put(t, "img-src 'self'; ");
    http_put(t, "form-action 'self'; frame-ancestors 'none'\r\n");
}

/*
 * Where to go: after a form its page again, for a directory its own name
 * with the "/".
 */
static void putLocation(const struct httpConn *hc, struct httpText *t)
{
    const char *query = hc->target + hc->query;
    const bool isDir = (hc->method != HTTP_POST)
                    && (strcmp(hc->target, LOGIN_PATH) != 0);

    http_put(t, "Location: ");
    if (isDir) {
        http_put(t, "./");
        http_putUrl(t, strrchr(hc->target, '/') + 1);
        http_put(t, "/");
    } else {
        http_printf(t, OWN_PATH "%s", hc->route->path);
        // Only what cannot end the line
        if (hc->route->ownQuery && isPlain(query)) {
            http_put(t, "?");
            http_put(t, query);
        }
    }
    http_put(t, "\r\n");
}

static void putHeader(struct httpServer *h, const struct httpConn *hc,
                      const uint32_t now, struct httpText *t)
{
    http_printf(t,
                "HTTP/1.1 %u %s\r\nConnection: close\r\n"
                "Cache-Control: no-store\r\n"
                "X-Content-Type-Options: nosniff\r\nContent-Type: %s\r\n",
                hc->status, findReason(hc->status)->reason, contentType(hc));

    if (hc->content == CONTENT_FILE) {
        http_printf(t, "Content-Length: %lu\r\n", (unsigned long)hc->size);
        if (hc->route != NULL)
            http_put(t, "Content-Disposition: attachment\r\n");
    } else {
        putPolicy(h, hc, t);
    }

    if (hc->status == 401)
        putChallenge(h, hc, now, t);
    if (hc->status == 405)
        http_put(t, "Allow: GET, HEAD\r\n");
    if (hc->status == 429)
        http_put(t, "Retry-After: 10\r\n");
    if (hc->content == CONTENT_REDIRECT)
        putLocation(hc, t);
    http_put(t, "\r\n");
}

static void putNote(const struct httpConn *hc, struct httpText *t)
{
    const struct httpReason *reason = findReason(hc->status);
    const bool closed = (hc->status == 403) && (hasPassword() == false);

    http_printf(t, "<!DOCTYPE html><title>%s</title><p>%s", reason->reason,
                closed ? "Set a network password on the radio first." :
                         reason->text);
}

static void putFailure(const struct httpServer *h, struct httpText *t)
{
    const struct scriptError *error = &h->scriptError;

    http_put(t, "<!DOCTYPE html><title>Script</title><p>");
    if (error->line > 0)
        http_printf(t, "Line %u: ", error->line);
    http_putEscaped(t, (error->text != NULL) ? error->text :
                                               "No memory for the script now");
}

/*
 * What is before the rows.
 */
static void putTop(const struct httpServer *h, const struct httpRoute *route,
                   struct httpText *t)
{
    // For phones too; dark if the user likes it so
    static const char style[] =
        "<meta name=\"viewport\" content=\"width=device-width\">"
        "<style>:root{color-scheme:light dark}body{max-width:50em;"
        "margin:auto;padding:.5em;font:1em sans-serif}"
        "p{overflow-wrap:anywhere}td{padding:.2em .5em;vertical-align:top}"
        "table{display:block;overflow-x:auto}img,svg{max-width:100%}"
        "input,button{font-size:1em;max-width:100%}"
        "main a{display:inline-block;padding:.4em .6em .4em 0}"
        "#o button{width:3em;height:3em;vertical-align:top}</style>";
    const char *title = (route->title != NULL) ? route->title : "Radio";

    // Without the icon the browser would ask for one
    http_put(t, "<!DOCTYPE html><html lang=\"en\"><meta charset=\"utf-8\">"
                "<link rel=\"icon\" href=\"data:,\">");
    if (h->air == false)
        http_put(t, style);
    http_printf(t, "<title>OpenRTX: %s</title>", title);
    http_printf(t, "<a href=\"" OWN_PATH "\">OpenRTX</a><h1>%s</h1>", title);
    if (hasScript(h, route))
        http_put(t, "<main>");
}

/*
 * A step of a page: 0 for its top, then its rows, then what is after them.
 *
 * @return true if there is another one.
 */
static bool putStep(const struct httpServer *h, const struct httpConn *hc,
                    struct httpPage *page, struct httpText *t)
{
    const uint32_t rows = h->air ? AIR_ROWS : HTTP_PAGE_ROWS;
    const struct httpRoute *route = hc->route;

    if (hc->rowsOver) {
        http_put(t, "</main><script>");
        http_put(t, httpScript_source(route->script));
        http_put(t, "</script>");
        return false;
    }
    if (hc->step == 0) {
        if (!route->isJson && !route->isText && !hc->rowsOnly)
            putTop(h, route, t);
        http_put(t, route->isTable ? "<table>" : "");
        return true;
    }

    const uint32_t index = hc->first + hc->step - 1;
    // By radio also the forms; but the first page has all of its links
    const bool isList = route->isTable || route->isList
                     || (h->air && (route != httpPages_status())
                         && (route->ownQuery == false));
    if (!isList || (hc->step <= rows))
        return route->row(page, index, t);

    // Is there one more? Then a link to it, in its place
    struct httpText probe = *t;
    if (route->row(page, index, &probe))
        http_printf(t, "%s<p><a href=\"?n=%lu\">More</a>",
                    route->isTable ? "</table>" : "", (unsigned long)index);
    return false;
}

/*
 * Fill a block with steps of a page. One that does not fit waits for the
 * next block; one too long for any block is sent in parts.
 *
 * @return true if the page is over.
 */
static bool fillPage(const struct httpServer *h, struct httpConn *hc,
                     const uint32_t now, struct httpText *t)
{
    char path[FS_PATH_MAX + 1] = "";
    struct httpPage page = describe(h, hc, now);

    page.path = path;
    if (hc->route->root != NULL)
        volumePath(hc, path);

    while (true) {
        const size_t before = t->len;

        page.cursor = hc->cursor;
        page.number = hc->number;
        t->skip = hc->offset;
        const bool more = putStep(h, hc, &page, t);

        if (t->full && (before > 0)) {
            t->len = before;
            return false;
        }
        if (t->full && (t->len > 0)) {
            hc->offset += t->len;
            return false;
        }

        // Also after what fits nowhere: it is left out
        t->full = false;
        hc->cursor = page.cursor;
        hc->number = page.number;
        hc->offset = 0;
        hc->step++;
        if (more)
            continue;
        if (hc->rowsOver || hc->rowsOnly || !hasScript(h, hc->route))
            return true;
        hc->rowsOver = 1;
    }
}

/*
 * The next bytes of a file. It is opened each time: nothing is held if the
 * PC does not come back, and the volume can go meanwhile.
 *
 * @return 1 at the end of the file, 0 before, or a negative errno value.
 */
static int fillFile(struct httpConn *hc, struct httpText *t)
{
    char path[FS_PATH_MAX + 1];
    struct fsFile *file;
    const uint32_t left = hc->size - hc->offset;
    const size_t room = t->size - t->len;
    const size_t len = (left < room) ? left : room;

    if (len == 0)
        return left == 0;
    if (volumePath(hc, path) == false)
        return -ENOENT;

    int ret = fs_open(&file, path, FS_O_READ);
    if (ret < 0)
        return ret;
    ret = fs_seek(file, hc->offset);
    if (ret == 0)
        ret = fs_read(file, t->buf + t->len, len);
    fs_close(file);
    if (ret < 0)
        return ret;
    // It became shorter: the length told before is wrong
    if ((size_t)ret != len)
        return -EIO;

    t->len += len;
    hc->offset += len;
    return hc->offset == hc->size;
}

/*
 * Fill the next block of the answer.
 *
 * @return 1 for the last one, 0 before, or a negative errno value.
 */
static int fill(struct httpServer *h, struct httpConn *hc, const uint32_t now,
                struct httpText *t)
{
    if (hc->headerSent == 0) {
        putHeader(h, hc, now, t);
        hc->headerSent = 1;
        if (t->full)
            return -EMSGSIZE;
        if (hc->method == HTTP_HEAD)
            return 1;
    }

    switch (hc->content) {
        case CONTENT_PAGE:
            return fillPage(h, hc, now, t);
        case CONTENT_FILE:
            return fillFile(hc, t);
        case CONTENT_SCRIPT:
            return scriptPage_fill(h->script, t, now);
        case CONTENT_FAILED:
            putFailure(h, t);
            return 1;
        case CONTENT_NOTE:
            putNote(hc, t);
            return 1;
        default:
            return 1;
    }
}

/*
 * Under the lock: go on reading.
 *
 * @return true if the buffer is ours to fill.
 */
static bool prepare(struct httpServer *h, const size_t index,
                    struct tcpConn *c, const uint32_t now)
{
    struct httpConn *hc = &h->conns[index];
    const uint32_t patience = h->air ? REQUEST_AIR_MS : REQUEST_MS;

    if (c->fresh) {
        if (c->state == TCP_SYN_RECEIVED)
            return false;
        c->fresh = false;
        httpServer_drop(h, index);
        memset(hc, 0x00, sizeof(*hc));
        hc->state = HTTP_REQUEST;
        hc->since = now;
    }

    if ((hc->state != HTTP_IDLE) && (hc->state < HTTP_DECIDE)) {
        readRequest(h, hc, c, now);
        if (hc->state < HTTP_DECIDE) {
            if (c->peerDone || ((now - hc->since) >= patience)) {
                hc->state = HTTP_IDLE;
                tcp_abort(c);
            }
            return false;
        }
        // The form stays in the buffer until the first block is written
        tcp_startSending(c);
    }

    if ((hc->state == HTTP_IDLE) || (tcp_canSend(c) == false))
        return false;

    tcp_hold(c);
    return true;
}

bool httpServer_run(struct httpServer *h, const size_t index,
                    struct tcpConn *c, pthread_mutex_t *mutex,
                    const uint32_t now)
{
    struct httpConn *hc = &h->conns[index];

    pthread_mutex_lock(mutex);
    const bool ready = prepare(h, index, c, now);
    pthread_mutex_unlock(mutex);
    if (ready == false)
        return false;

    if (hc->state == HTTP_DECIDE) {
        decide(h, hc, (hc->form != NULL) ? hc->form : (const char *)c->buf,
               now);
        hc->state = HTTP_SEND;
    }

    struct httpText t = {
        .buf = (char *)c->buf,
        .size = TCP_BLOCK,
    };
    const int ret = fill(h, hc, now, &t);
    if (ret != 0) {
        hc->state = HTTP_IDLE;
        httpServer_drop(h, index);
    }

    pthread_mutex_lock(mutex);
    tcp_send(c, t.len, ret == 1);
    if (ret < 0)
        tcp_abort(c);
    pthread_mutex_unlock(mutex);

    // A script that only waits has nothing to do at once
    return (ret == 0) && (t.len > 0);
}
