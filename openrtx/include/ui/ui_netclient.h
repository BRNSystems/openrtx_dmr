/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef UI_NETCLIENT_H
#define UI_NETCLIENT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/graphics.h"
#include "core/input.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * The screens of the Tools menu that use the network as a client,
 * docs/specs/net-clients.md. Only the UI thread calls them.
 */

/**
 * The way to the network, ui_netclient.c: the setting net_way, and USB
 * Network started for these screens when it is the PC.
 */

/**
 * Start the way chosen.
 *
 * @param link: receives the enum netLink to use.
 * @return NULL, or why it cannot be used.
 */
const char *_ui_netWayStart(uint8_t *link);

/**
 * Leave it: USB Network ends if these screens started it.
 */
void _ui_netWayStop(void);

/**
 * @return true while USB Network runs for these screens.
 */
bool _ui_netWayOnUsb(void);

/**
 * Choose the other way. The one in use is left.
 */
void _ui_netWayStep(void);

/**
 * @return the name of the way chosen.
 */
const char *_ui_netWayName(void);

/**
 * One line to type, with multi-tap or as digits.
 */

/**
 * What came of a key.
 */
enum netLineResult {
    NET_LINE_TYPING = 0,
    NET_LINE_DONE, ///< Enter: see _ui_netLineText().
    NET_LINE_LEFT, ///< ESC on an empty line, or a long one.
};

/**
 * Start typing.
 *
 * @param title: what is typed; kept.
 * @param text: the line to start with.
 * @param size: most characters, with the NUL; URL_SIZE at most.
 * @param digits: with the keys as digits, '*' a dot. '#' changes it.
 * @return false without memory.
 */
bool _ui_netLineOpen(const char *title, const char *text, const size_t size,
                     const bool digits);

/**
 * Stop typing. Safe when it was not started.
 */
void _ui_netLineClose(void);

/**
 * @return true between _ui_netLineOpen() and _ui_netLineClose().
 */
bool _ui_netLineIsOpen(void);

/**
 * @param msg: the key.
 * @return enum netLineResult.
 */
uint8_t _ui_netLineKey(const kbd_msg_t msg);

/**
 * @return the line, up to _ui_netLineClose().
 */
const char *_ui_netLineText(void);

/**
 * Draw it on a cleared screen.
 */
void _ui_drawNetLine(void);

/**
 * Width of a character in the font of the texts, for text_wrap(): 0 for the
 * marks of html_text.h.
 */
uint16_t _ui_netCharWidth(const char c);

#define NET_TEXT_ROWS_MAX 15 ///< Most lines on a large screen.

/**
 * @return lines of text between the top and the bottom line.
 */
uint8_t _ui_netTextRows(void);

/**
 * @param row: line of the text, 0 is the first.
 * @return where to print it.
 */
point_t _ui_netTextPos(const uint8_t row);

/**
 * The text browser, ui_browser.c: open, a key, a tick, close, draw.
 *
 * @return for Enter 0 or a negative errno value, for a key false when it is
 * to be left, for the tick true if something changed.
 */
int _ui_browserEnter(void);
bool _ui_browserKey(const kbd_msg_t msg);
bool _ui_browserTick(void);
void _ui_browserExit(void);
void _ui_drawBrowser(void);

/**
 * The terminal and IRC, ui_terminal.c, as the browser.
 *
 * @param isIrc: IRC.
 */
int _ui_terminalEnter(const bool isIrc);
bool _ui_terminalKey(const kbd_msg_t msg);
bool _ui_terminalTick(void);
void _ui_terminalExit(void);
void _ui_drawTerminal(void);

#ifdef __cplusplus
}
#endif

#endif // UI_NETCLIENT_H
