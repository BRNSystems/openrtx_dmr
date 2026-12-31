/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/browser.h"
#include "core/fs.h"
#include "core/http_client.h"
#include "core/net_guard.h"
#include "core/net_services.h"
#include "core/net_socket.h"
#include "core/utils.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define HISTORY 4
#define REDIRECTS_MAX 3
#define FORM_SIZE 384     ///< Longest form sent with POST.
#define REQUEST_SIZE 1100 ///< With credentials, without a form.
#define READ_SIZE 128
#define READS 8           ///< Pieces read in one call.
#define PAGE_MAX 262144   ///< Bytes read of a page, in the search of the end.
#define HEAD_MAX 8192     ///< Bytes before a page begins.
#define SILENCE_MS 300000 ///< Longest wait: by radio others may talk.
#define HEAD_MS 600000    ///< From the request to the page.
#define LOAD_MS 1800000   ///< To all that is shown of it.

struct visited {
    char url[URL_SIZE];
    uint32_t from;
};

struct browser {
    struct htmlText page;
    struct httpReply reply;
    struct httpLogin login;
    struct httpChallenge challenge; ///< The last one of loginHost.
    struct visited visited[HISTORY];
    char url[URL_SIZE];
    char loginHost[URL_HOST_SIZE]; ///< Whom the login is for, "" for nobody.
    char *form;                    ///< Sent with POST, NULL for GET.
    char *request;                 ///< What is still to be sent.
    struct fsFile *file;
    const char *note;
    uint32_t bytes;
    uint32_t heard; ///< When something came last.
    uint32_t began;
    uint16_t requestLen;
    uint16_t sent;
    uint16_t loginPort;
    uint8_t state;
    uint8_t link;
    uint8_t depth;  ///< Pages in visited.
    uint8_t redirects;
    bool connected; ///< The socket is ours.
    bool withLogin; ///< The request had credentials.
    bool started;   ///< The head was looked at.
    bool changed;
    bool timed;     ///< heard and began are set.
};

static struct browser *b;

static void finish(const uint8_t state, const char *note)
{
    if (b->connected)
        netSocket_disconnect();
    if (b->file != NULL)
        fs_close(b->file);
    b->file = NULL;
    free(b->request);
    b->request = NULL;
    b->state = state;
    b->note = note;
    b->changed = true;
}

static bool loginFits(const char *host, const uint16_t port)
{
    return (b->loginHost[0] != '\0') && (b->loginPort == port)
        && (strcmp(b->loginHost, host) == 0);
}

static bool makeRequest(void)
{
    const size_t size = REQUEST_SIZE
                      + ((b->form != NULL) ? strlen(b->form) : 0);
    struct httpRequest request = { .url = b->url,
                                   .form = b->form,
                                   .challenge = &b->challenge };
    char host[URL_HOST_SIZE];
    uint16_t port;

    for (size_t i = 0; i < ARRAY_SIZE(request.random); i++)
        request.random[i] = netServices_random();
    url_split(b->url, host, &port);
    b->withLogin = loginFits(host, port)
                && (b->challenge.scheme == HTTP_SCHEME_DIGEST);
    if (b->withLogin)
        request.login = &b->login;

    // A station is called by its ID, but it knows itself by its address
    if (host[strspn(host, "0123456789")] == '\0') {
        struct netSocketStatus net;
        netSocket_status(&net);
        sniprintf(host, sizeof(host), "%u.%u.%u.%u", (unsigned)(net.ip >> 24),
                  (unsigned)((net.ip >> 16) & 0xFF),
                  (unsigned)((net.ip >> 8) & 0xFF), (unsigned)(net.ip & 0xFF));
        request.host = host;
    }

    b->request = (char *)malloc(size);
    if (b->request == NULL)
        return false;
    b->requestLen = httpClient_request(&request, b->request, size);
    b->sent = 0;
    return b->requestLen > 0;
}

static void connectSite(void)
{
    char host[URL_HOST_SIZE];
    uint16_t port;
    int ret = 0;

    if (b->connected == false) {
        ret = netSocket_open(b->link);
        b->connected = (ret == 0);
    }
    url_split(b->url, host, &port);
    if (ret == 0)
        ret = netSocket_connect(host, port, NET_SOCKET_TCP);
    if (ret != 0)
        finish(BROWSER_FAILED, netSocket_problem(ret));
    else if (makeRequest() == false)
        finish(BROWSER_FAILED, "No memory");
}

static void openFile(const char *path)
{
    if ((netGuard_pathOk(path) == false)
        || (fs_open(&b->file, path, FS_O_READ) < 0)) {
        b->file = NULL;
        finish(BROWSER_FAILED, "No such file");
    }
}

/*
 * Load b->url.
 */
static void load(const uint32_t from)
{
    const char *path = url_file(b->url);

    finish(BROWSER_LOADING, NULL);
    httpReply_init(&b->reply);
    htmlText_init(&b->page, false, from);
    b->bytes = 0;
    b->started = false;
    b->timed = false;
    if (path != NULL)
        openFile(path);
    else
        connectSite();
}

static void setForm(const char *form)
{
    free(b->form);
    b->form = NULL;
    if (form != NULL)
        b->form = strdup(form);
}

/*
 * Load a page of the user's choice.
 */
static void visit(const char *url, const char *form)
{
    char fresh[URL_SIZE];

    // Often a part of the page that goes
    memcpy(fresh, url, strlen(url) + 1);
    if ((b->url[0] != '\0') && (strcmp(b->url, fresh) != 0)) {
        if (b->depth == HISTORY) {
            memmove(&b->visited[0], &b->visited[1],
                    (HISTORY - 1) * sizeof(b->visited[0]));
            b->depth--;
        }
        struct visited *last = &b->visited[b->depth++];
        memcpy(last->url, b->url, sizeof(last->url));
        last->from = b->page.from;
    }

    setForm(form);
    b->redirects = 0;
    memcpy(b->url, fresh, sizeof(b->url));
    load(0);
}

static const char *urlProblem(const int error)
{
    switch (error) {
        case -EPROTONOSUPPORT:
            return "Only http://";
        case -EPERM:
            return "Not from here";
        case -ENAMETOOLONG:
            return "Address too long";
        default:
            return "Not an address";
    }
}

/*
 * User's side
 */

int browser_open(const uint8_t link)
{
    if (b != NULL)
        return -EBUSY;

    b = (struct browser *)calloc(1, sizeof(*b));
    if (b == NULL)
        return -ENOMEM;

    b->link = link;
    htmlText_init(&b->page, false, 0);
    return 0;
}

void browser_close(void)
{
    if (b == NULL)
        return;

    finish(BROWSER_EMPTY, NULL);
    if (b->connected)
        netSocket_close();
    setForm(NULL);
    // The password does not stay in free memory
    memset(b, 0x00, sizeof(*b));
    free(b);
    b = NULL;
}

void browser_go(const char *address)
{
    char url[URL_SIZE];
    const int ret = url_resolve(url, NULL, address);

    if (ret != 0) {
        b->note = urlProblem(ret);
        b->changed = true;
        return;
    }
    visit(url, NULL);
}

/*
 * Send the form of an item.
 */
static void submit(const uint8_t item)
{
    const struct htmlForm *form = NULL;
    char url[URL_SIZE];
    char *text = (char *)malloc(FORM_SIZE);
    int ret = -ENOMEM;

    if (text != NULL)
        ret = htmlText_submit(&b->page, item, text, FORM_SIZE);
    if (ret == 0) {
        form = &b->page.forms[b->page.items[item].form];
        ret = url_resolve(url, b->url, b->page.store + form->action);
    }
    if ((ret == 0) && !form->post) {
        // RFC 3986 and HTML: a query there before goes
        const size_t len = strcspn(url, "?");
        if ((len + 1 + strlen(text)) < sizeof(url))
            sniprintf(url + len, sizeof(url) - len, "?%s", text);
        else
            ret = -ENAMETOOLONG;
    }

    if (ret == 0)
        visit(url, form->post ? text : NULL);
    else if (ret == -ENOTSUP)
        b->note = "Form not possible";
    else
        b->note = (ret == -EMSGSIZE) ? "Too long" : urlProblem(ret);
    b->changed = true;
    free(text);
}

void browser_follow(const uint8_t item)
{
    char url[URL_SIZE];

    if ((item >= b->page.itemCount) || (b->state != BROWSER_SHOWN))
        return;
    if (b->page.items[item].kind != HTML_LINK) {
        submit(item);
        return;
    }

    const char *target = b->page.store + b->page.items[item].name;
    const int ret = url_resolve(url, b->url, target);
    if (ret == 0) {
        visit(url, NULL);
        return;
    }
    b->note = urlProblem(ret);
    b->changed = true;
}

void browser_back(void)
{
    if (b->depth == 0)
        return;

    const struct visited *last = &b->visited[--b->depth];
    setForm(NULL);
    b->redirects = 0;
    memcpy(b->url, last->url, sizeof(b->url));
    load(last->from);
}

void browser_again(const bool next)
{
    if ((b->url[0] == '\0') || (next && (b->page.next == 0)))
        return;

    // A form is sent once
    setForm(NULL);
    b->redirects = 0;
    load(next ? b->page.next : 0);
}

void browser_stop(void)
{
    if (b->state == BROWSER_LOADING)
        finish((b->page.len > 0) ? BROWSER_SHOWN : BROWSER_FAILED, "Stopped");
}

void browser_login(const char *user, const char *password)
{
    if (b->state != BROWSER_LOGIN)
        return;

    sniprintf(b->login.user, sizeof(b->login.user), "%s", user);
    sniprintf(b->login.password, sizeof(b->login.password), "%s", password);
    url_split(b->url, b->loginHost, &b->loginPort);
    load(b->page.from);
}

char *browser_field(const uint8_t item)
{
    if ((item >= b->page.itemCount) || (b->page.items[item].kind != HTML_FIELD))
        return NULL;

    return b->page.typed[b->page.items[item].field];
}

void browser_view(struct browserView *view)
{
    struct netSocketStatus net = { 0 };

    if (b->connected)
        netSocket_status(&net);
    view->page = &b->page;
    view->url = b->url;
    view->note = b->note;
    view->bytes = b->bytes;
    view->status = b->reply.status;
    view->state = b->state;
    view->canGoBack = (b->depth > 0);
    view->limited = net.limited && (b->state == BROWSER_LOADING);
}

/*
 * Loading
 */

static void redirect(void)
{
    char url[URL_SIZE];
    const uint16_t status = b->reply.status;
    const char *target = b->reply.location;

    if (b->redirects == REDIRECTS_MAX) {
        finish(BROWSER_FAILED, "Leads in circles");
        return;
    }
    if (target[0] == '\0') {
        finish(BROWSER_FAILED, "Address too long");
        return;
    }
    // These would have the form sent once more, to someone else
    if ((b->form != NULL) && ((status == 307) || (status == 308))) {
        finish(BROWSER_FAILED, "Form sent elsewhere");
        return;
    }
    const int ret = url_resolve(url, b->url, target);
    if (ret != 0) {
        finish(BROWSER_FAILED, urlProblem(ret));
        return;
    }

    b->redirects++;
    setForm(NULL);
    memcpy(b->url, url, sizeof(b->url));
    load(b->page.from);
}

static void askPassword(void)
{
    char host[URL_HOST_SIZE];
    uint16_t port;
    const bool hadLogin = b->withLogin;

    if (b->reply.challenge.scheme != HTTP_SCHEME_DIGEST) {
        finish(BROWSER_FAILED, "Password not safe");
        return;
    }

    b->challenge = b->reply.challenge;
    url_split(b->url, host, &port);
    // Known already: only the nonce was missing, or too old
    if (loginFits(host, port) && (!hadLogin || b->challenge.stale)) {
        if (b->redirects == REDIRECTS_MAX) {
            finish(BROWSER_FAILED, "Leads in circles");
            return;
        }
        b->redirects++;
        load(b->page.from);
        return;
    }
    finish(BROWSER_LOGIN, hadLogin ? "Wrong password" : NULL);
}

/*
 * The head of the reply has come.
 */
static void takeHead(void)
{
    const struct httpReply *r = &b->reply;

    b->started = true;
    if (r->status == 401) {
        askPassword();
    } else if ((r->status == 301) || (r->status == 302) || (r->status == 303)
               || (r->status == 307) || (r->status == 308)) {
        redirect();
    } else if ((r->content == HTTP_CONTENT_OTHER) && !r->done) {
        finish(BROWSER_FAILED, "Not a text");
    } else {
        if (r->status >= 400)
            b->note = "Error";
        htmlText_init(&b->page, r->content != HTTP_CONTENT_HTML, b->page.from);
    }
}

static void takeBody(const uint8_t *data, const size_t len)
{
    if ((htmlText_read(&b->page, data, len) == false) || (b->bytes > PAGE_MAX))
        finish(BROWSER_SHOWN, b->note);
    b->changed = true;
}

static bool isHtml(const char *path)
{
    const char *dot = strrchr(path, '.');

    return (dot != NULL)
        && ((strcasecmp(dot, ".html") == 0) || (strcasecmp(dot, ".htm") == 0));
}

static void pollFile(void)
{
    uint8_t buf[READ_SIZE];

    if (b->started == false)
        htmlText_init(&b->page, !isHtml(b->url), b->page.from);
    b->started = true;

    for (uint8_t i = 0; (i < READS) && (b->state == BROWSER_LOADING); i++) {
        const int len = fs_read(b->file, buf, sizeof(buf));
        if (len <= 0) {
            finish(BROWSER_SHOWN, (len < 0) ? "Cannot be read" : NULL);
            return;
        }
        b->bytes += len;
        takeBody(buf, len);
    }
}

static void sendRequest(void)
{
    const int len = netSocket_write(b->request + b->sent,
                                    b->requestLen - b->sent);

    if (len > 0)
        b->sent += len;
    if (b->sent == b->requestLen) {
        free(b->request);
        b->request = NULL;
    }
}

/*
 * The connection is over, and all of it was read.
 */
static void takeEnd(const struct netSocketStatus *net)
{
    httpReply_end(&b->reply);
    if (b->reply.done)
        finish(BROWSER_SHOWN, b->note);
    else if (b->page.len > 0)
        finish(BROWSER_SHOWN, "Cut off");
    else
        finish(BROWSER_FAILED,
               netSocket_problem((net->error != 0) ? net->error : -ECONNRESET));
}

static void pollNet(const uint32_t now)
{
    struct netSocketStatus net;
    uint8_t buf[READ_SIZE];

    if (b->timed == false) {
        b->heard = now;
        b->began = now;
    }
    b->timed = true;

    // Whoever sends a little now and then must not hold the radio for ever
    if ((now - b->began) >= (b->started ? LOAD_MS : HEAD_MS)) {
        if (b->page.len > 0)
            finish(BROWSER_SHOWN, "Cut off");
        else
            finish(BROWSER_FAILED, netSocket_problem(-ETIMEDOUT));
        b->changed = true;
        return;
    }

    netSocket_status(&net);
    if (net.canWrite && (b->request != NULL))
        sendRequest();

    for (uint8_t i = 0; i < READS; i++) {
        size_t len = netSocket_read(buf, sizeof(buf));
        if (len == 0) {
            // What came before the end may have come just now
            if ((net.state >= NET_SOCKET_DONE) && !net.unread)
                takeEnd(&net);
            else if ((now - b->heard) >= SILENCE_MS)
                finish(BROWSER_FAILED, netSocket_problem(-ETIMEDOUT));
            return;
        }

        b->heard = now;
        b->bytes += len;
        b->changed = true;
        len = httpReply_take(&b->reply, buf, len);
        if (b->reply.bodyBegun && !b->started)
            takeHead();
        // A redirect has begun another page
        if ((b->state != BROWSER_LOADING) || !b->started) {
            if (b->reply.broken || (b->bytes > HEAD_MAX))
                finish(BROWSER_FAILED, "Not a web server");
            if ((b->state != BROWSER_LOADING) || (b->bytes == 0))
                return;
            continue;
        }
        takeBody(buf, len);
        if (b->state != BROWSER_LOADING)
            return;
        if (b->reply.done || b->reply.broken) {
            finish(BROWSER_SHOWN, b->reply.broken ? "Cut off" : b->note);
            return;
        }
    }
}

bool browser_poll(const uint32_t now)
{
    if ((b->state == BROWSER_LOADING) && (b->file != NULL))
        pollFile();
    else if (b->state == BROWSER_LOADING)
        pollNet(now);

    const bool changed = b->changed;
    b->changed = false;
    return changed;
}
