/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_QR_CODE

#include "core/channel_text.h"
#include "core/graphics.h"
#include "core/position.h"
#include "core/qr.h"
#include "core/state.h"
#include "ui/ui_default.h"
#include "ui/ui_field.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>

/*
 * Tools > More tools > QR code, docs/specs/comfort.md.
 */

#define CODE_TOP 16 ///< Under the title.
#define CODE_HEIGHT (CONFIG_SCREEN_HEIGHT - CODE_TOP)
#define DEGREES_SIZE 16
#define MHZ 1000000UL

/**
 * The page, on the heap while it is open.
 */
struct qrPage {
    struct qrCode code;
    char text[QR_TEXT_MAX + 1]; ///< Empty: there is nothing to show.
};

static struct qrPage *page;

static const char *const titles[QR_CONTENTS] = {
    [QR_POSITION] = "Position", [QR_MAP] = "Map link",
    [QR_CALLSIGN] = "Callsign", [QR_DMR_ID] = "DMR ID",
    [QR_CHANNEL] = "Channel",
};

static void positionText(char *buf, const size_t size, const bool map)
{
    char lat[DEGREES_SIZE];
    char lon[DEGREES_SIZE];
    struct position here;

    if (position_get(&here, &state.gps_data, &state.settings) == POSITION_NONE)
        return;

    _ui_fieldDegrees(lat, sizeof(lat), here.latitude);
    _ui_fieldDegrees(lon, sizeof(lon), here.longitude);
    if (map)
        snprintf(buf, size,
                 "https://www.openstreetmap.org/?mlat=%s&mlon=%s&zoom=15", lat,
                 lon);
    else
        snprintf(buf, size, "geo:%s,%s", lat, lon);
}

static void channelText(char *buf, const size_t size)
{
    const channel_t *ch = &state.channel;

    // A frequency typed in has no name
    snprintf(buf, size, "%.*s%sRX %lu.%06lu MHz TX %lu.%06lu MHz %s",
             CPS_STR_SIZE - 1, ch->name, (ch->name[0] != '\0') ? " " : "",
             (unsigned long)(ch->rx_frequency / MHZ),
             (unsigned long)(ch->rx_frequency % MHZ),
             (unsigned long)(ch->tx_frequency / MHZ),
             (unsigned long)(ch->tx_frequency % MHZ),
             chtext_modeName(ch->mode));
}

/*
 * Make the code of what is now: a position does not change under the reader.
 */
static void refresh(void)
{
    char *text = page->text;
    const size_t size = sizeof(page->text);

    text[0] = '\0';
    switch (state.settings.qrContent) {
        case QR_POSITION:
            positionText(text, size, false);
            break;
        case QR_MAP:
            positionText(text, size, true);
            break;
        case QR_CALLSIGN:
            snprintf(text, size, "%s", state.settings.callsign);
            break;
        case QR_DMR_ID:
            if (state.settings.dmr_id != 0)
                snprintf(text, size, "DMR ID %lu",
                         (unsigned long)state.settings.dmr_id);
            break;
        case QR_CHANNEL:
            channelText(text, size);
            break;
        default:
            break;
    }

    if ((text[0] != '\0') && (qr_encode(&page->code, text) < 0))
        text[0] = '\0';
}

static int enter(void)
{
    page = malloc(sizeof(*page));
    if (page == NULL)
        return -ENOMEM;

    refresh();
    return 0;
}

static void leave(void)
{
    free(page);
    page = NULL;
}

static bool key(const kbd_msg_t msg, bool *home)
{
    const uint8_t content = state.settings.qrContent;

    (void)home;
    if (msg.keys & KEY_ESC)
        return false;

    if (msg.keys & (KEY_LEFT | KEY_UP | KNOB_LEFT))
        state.settings.qrContent = (content + QR_CONTENTS - 1U) % QR_CONTENTS;
    else if (msg.keys & (KEY_RIGHT | KEY_DOWN | KNOB_RIGHT))
        state.settings.qrContent = (content + 1U) % QR_CONTENTS;
    else if (!(msg.keys & KEY_ENTER))
        return true;

    refresh();
    return true;
}

/*
 * Black on white whatever the theme: some readers want it so.
 */
static void drawCode(const struct qrCode *qr)
{
    static const color_t white = { 255, 255, 255, 255 };
    static const color_t black = { 0, 0, 0, 255 };
    const uint16_t modules = qr->size + (2U * QR_QUIET);
    const uint16_t scale = CODE_HEIGHT / modules;
    const uint16_t side = modules * scale;
    const point_t corner = {
        (int16_t)((CONFIG_SCREEN_WIDTH - side) / 2),
        (int16_t)(CODE_TOP + ((CODE_HEIGHT - side) / 2)),
    };

    gfx_drawRect(corner, side, side, white, true);
    for (int y = 0; y < qr->size; y++) {
        for (int x = 0; x < qr->size; x++) {
            if (!qr_isDark(qr, x, y))
                continue;
            const point_t pos = {
                (int16_t)(corner.x + ((x + QR_QUIET) * scale)),
                (int16_t)(corner.y + ((y + QR_QUIET) * scale)),
            };
            gfx_drawRect(pos, scale, scale, black, true);
        }
    }
}

static void draw(void)
{
    const uint8_t content = state.settings.qrContent;
    const char *title = (content < QR_CONTENTS) ? titles[content] : "QR code";

    if (page->text[0] == '\0') {
        _ui_fieldMessage(title, "Not known");
        _ui_fieldHint("Left/Right: other");
        return;
    }

    _ui_fieldTitle(title);
    drawCode(&page->code);
}

const struct fieldTool ui_qrTool = {
    .name = "QR code",
    .enter = enter,
    .leave = leave,
    .key = key,
    .draw = draw,
};

#endif // CONFIG_QR_CODE
