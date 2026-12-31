/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_TOOLS

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/calc.h"
#include "core/cipher.h"
#include "core/formulas.h"
#include "core/graphics.h"
#include "core/input.h"
#include "core/text_edit.h"
#include "core/utils.h"
#include "interfaces/delays.h"
#include "ui/ui_default.h"
#ifdef CONFIG_NET_CLIENTS
#include "ui/ui_netclient.h"
#endif
#include "ui/ui_field.h"

#define TEXT_MAX 96       ///< Characters of a text typed in.
#define ROW_MAX 48        ///< Bytes of a row drawn, on the UI stack.
#define KEY_MAX 16        ///< Characters of a cipher key.
#define RESULT_MAX 480    ///< Characters of a cipher's result.
#define NUMBER_MAX 16     ///< Characters of a number typed in a form.
#define VALUE_DIGITS 6    ///< Significant digits shown in forms.
#define CALC_DIGITS 12    ///< Significant digits of a calculator result.
#define CURSOR_MARK '|'   ///< Drawn at the cursor.
#define KEY_STAR_INDEX 10 ///< input_getPressedChar() of '*'.
#define KEY_HASH_INDEX 11 ///< input_getPressedChar() of '#'.

/*
 * Symbols of each key for texts, in the order of input_getPressedChar():
 * the digits, then '*' and '#'.
 */
static const char *const textSymbols[] = {
    " 0",      ".,?!1'\"",  "abc2ABC",         "def3DEF",
    "ghi4GHI", "jkl5JKL",   "mno6MNO",         "pqrs7PQRS",
    "tuv8TUV", "wxyz9WXYZ", "-/*+=:;()_@&%<>", "#",
};

/// Operators of the calculator's '*' key, multi-tap.
static const char calcOperators[] = "+-*/^().%";

/// Names of the calculator's '#' key, multi-tap: whole tokens.
static const char *const calcTokens[] = {
    "sqrt(", "ln(",   "log(",  "exp(", "sin(", "cos(", "tan(",
    "asin(", "acos(", "atan(", "abs(", "pi",   "e",    "ans",
};

static const char *const menuNames[] = {
    "Calculator",
    "Ciphers",
    "RF calculations",
    "Unit conversion",
    "Diagnostics",
#ifdef CONFIG_NET_TOOLS
    "Ping",
    "Packets heard",
#ifdef CONFIG_NET_SERVICES
    "Status by radio",
    "All addresses",
#endif
#endif
#ifdef CONFIG_NET_CLIENTS
    "Web pages",
    "Terminal",
    "IRC",
#endif
#ifdef CONFIG_FIELD_TOOLS
    "More tools",
#endif
#ifdef CONFIG_SCRIPT
    "Scripts",
#endif
#ifdef CONFIG_DMR
    "DMR call",
#endif
};

enum toolsMenu {
    MENU_CALC = 0,
    MENU_CIPHER,
    MENU_RF,
    MENU_UNITS,
    MENU_DIAG,
#ifdef CONFIG_NET_TOOLS
    MENU_PING,
    MENU_HEARD,
#ifdef CONFIG_NET_SERVICES
    MENU_REMOTE,
    MENU_ADDRESSES,
#endif
#endif
#ifdef CONFIG_NET_CLIENTS
    MENU_WEB,
    MENU_TERMINAL,
    MENU_IRC,
#endif
#ifdef CONFIG_FIELD_TOOLS
    MENU_FIELD,
#endif
#ifdef CONFIG_SCRIPT
    MENU_SCRIPTS,
#endif
#ifdef CONFIG_DMR
    MENU_DMR_CALL,
#endif
};

enum toolsView {
    VIEW_MENU = 0,
    VIEW_LIST,
    VIEW_CALC,
    VIEW_CIPHER,
    VIEW_FORM,
    VIEW_DIAG,
    VIEW_PING,
    VIEW_HEARD,
    VIEW_REMOTE,
    VIEW_ADDRESSES,
    VIEW_WEB,
    VIEW_TERMINAL,
    VIEW_SCRIPTS,
    VIEW_DMR_CALL,
    VIEW_FIELD,
};

enum cipherRow { ROW_KIND = 0, ROW_KEY, ROW_TEXT, CIPHER_ROWS };

/**
 * Undo of a short ESC that turned out to be the start of a long one.
 */
struct escUndo {
    struct textEdit *te; ///< The text the ESC deleted from, or NULL.
    size_t cursor;       ///< Cursor before the delete.
    char c;              ///< Character deleted.
    bool dirty;          ///< dirty before the delete.
};

/**
 * The tools, on the heap while the screen is open.
 */
struct tools {
    double in[FORMULA_INPUTS_MAX];   ///< Form inputs.
    double out[FORMULA_OUTPUTS_MAX]; ///< Form outputs.
    double ans;                      ///< Last calculator result.
    long long lastTap;               ///< Time of the last '#' token.
    const struct formula *formula;   ///< Formula of the form.
    const char *note;                ///< Message on the bottom line.
    struct escUndo undo;             ///< Of the last short ESC.
    struct textEdit text;            ///< Calculator or cipher text.
    struct textEdit key;             ///< Cipher key.
    size_t tokenLen;                 ///< Characters of the last token.
    uint8_t view;                    ///< enum toolsView.
    uint8_t menu;                    ///< Selected in the menu.
    uint8_t group;                   ///< enum formulaGroup listed.
    uint8_t listSel;                 ///< Selected in the list.
    uint8_t selected;                ///< Selected row of a view.
    uint8_t cipher;                  ///< enum cipherKind.
    uint8_t token;                   ///< Index of the last token.
    bool direct;                     ///< Opened at a field tool.
    bool decode;                     ///< Cipher decodes.
    bool editing;                    ///< A number is being typed.
    bool formOk;                     ///< Outputs are valid.
    bool tokenOpen;                  ///< '#' may still change the token.
    char number[NUMBER_MAX + 1];     ///< Number being typed.
    char textBuf[TEXT_MAX + 1];      ///< Text of the calculator or cipher.
    char keyBuf[KEY_MAX + 1];        ///< Key of the cipher.
    char result[RESULT_MAX + 1];     ///< Cipher result.
    char calcResult[CALC_FORMAT_MAX];
    char window[TEXT_MAX + 2];       ///< Text with the cursor mark.
};

static struct tools *tl;

int _ui_toolsEnter(void)
{
    free(tl);
    tl = calloc(1, sizeof(struct tools));
    if (tl == NULL)
        return -ENOMEM;

    textedit_init(&tl->text, tl->textBuf, 0, TEXT_MAX);
    textedit_init(&tl->key, tl->keyBuf, 0, KEY_MAX);
    return 0;
}

#ifdef CONFIG_FIELD_TOOLS
int _ui_toolsEnterField(const struct fieldTool *tool)
{
    int ret = _ui_toolsEnter();
    if (ret < 0)
        return ret;

    ret = _ui_fieldOpen(tool);
    if (ret < 0) {
        _ui_toolsExit();
        return ret;
    }

    tl->view = VIEW_FIELD;
    tl->direct = true;
    return 0;
}
#endif

void _ui_toolsExit(void)
{
    _ui_diagExit();
#ifdef CONFIG_NET_TOOLS
    _ui_netToolsExit();
#endif
#ifdef CONFIG_NET_CLIENTS
    _ui_browserExit();
    _ui_terminalExit();
#endif
#ifdef CONFIG_SCRIPT
    _ui_scriptsExit();
#endif
#ifdef CONFIG_FIELD_TOOLS
    _ui_fieldExit();
#endif
    free(tl);
    tl = NULL;
}

bool _ui_toolsOpen(void)
{
    return tl != NULL;
}

/*
 * Lists
 */

static size_t groupCount(const uint8_t group)
{
    size_t n = 0;

    for (size_t i = 0; i < formula_count(); i++) {
        if (formula_get(i)->group == group)
            n++;
    }

    return n;
}

static const struct formula *groupFormula(const uint8_t group, size_t index)
{
    for (size_t i = 0; i < formula_count(); i++) {
        const struct formula *f = formula_get(i);
        if ((f->group == group) && (index-- == 0))
            return f;
    }

    return NULL;
}

/*
 * Move a selection in a list of count rows, wrapping around.
 */
static uint8_t moveSelection(const uint8_t sel, const size_t count,
                             const kbd_msg_t msg)
{
    if ((msg.keys & KEY_UP) || (msg.keys & KNOB_LEFT))
        return (sel == 0) ? (uint8_t)(count - 1) : (uint8_t)(sel - 1);
    if ((msg.keys & KEY_DOWN) || (msg.keys & KNOB_RIGHT))
        return (uint8_t)((sel + 1) % count);

    return sel;
}

#ifdef CONFIG_NET_SERVICES
static void addressesKey(const kbd_msg_t msg)
{
    if (msg.keys & KEY_ESC)
        tl->view = VIEW_MENU;
    else
        tl->selected = moveSelection(tl->selected, _ui_netOverviewRows(), msg);
}
#endif

static void textReset(struct textEdit *te, char *buf, const size_t cap)
{
    buf[0] = '\0';
    textedit_init(te, buf, 0, cap);
}

/*
 * The text row edited by the cipher, or NULL on its other rows.
 */
static struct textEdit *cipherText(void)
{
    if (tl->selected == ROW_TEXT)
        return &tl->text;
    if ((tl->selected == ROW_KEY) && cipher_hasKey(tl->cipher))
        return &tl->key;
    return NULL;
}

static void computeCipher(void)
{
    const int ret = cipher_apply(tl->cipher, tl->decode, tl->textBuf,
                                 tl->keyBuf, tl->result, sizeof(tl->result));

    tl->note = NULL;
    if (ret == -ENOSPC)
        tl->note = "Result cut";
    else if (ret < 0)
        tl->note = (cipher_hasKey(tl->cipher) && (tl->keyBuf[0] == '\0')) ?
                       "Type a key" :
                       "Bad text or key";
}

static void computeForm(void)
{
    tl->formOk = (formula_compute(tl->formula, tl->in, tl->out) == 0);
    tl->note = tl->formOk ? NULL : "Out of range";
}

static void openForm(const struct formula *f)
{
    tl->formula = f;
    for (size_t i = 0; i < f->inputCount; i++)
        tl->in[i] = f->inputs[i].def;
    tl->selected = 0;
    tl->editing = false;
    tl->view = VIEW_FORM;
    computeForm();
}

static bool menuKey(const kbd_msg_t msg)
{
    if (msg.keys & KEY_ESC)
        return false;

    tl->menu = moveSelection(tl->menu, ARRAY_SIZE(menuNames), msg);
    if (!(msg.keys & KEY_ENTER))
        return true;

    tl->selected = 0;
    tl->note = NULL;
    switch (tl->menu) {
        case MENU_CALC:
            textReset(&tl->text, tl->textBuf, TEXT_MAX);
            tl->calcResult[0] = '\0';
            tl->view = VIEW_CALC;
            break;
        case MENU_CIPHER:
            textReset(&tl->text, tl->textBuf, TEXT_MAX);
            tl->selected = ROW_TEXT;
            tl->view = VIEW_CIPHER;
            computeCipher();
            break;
        case MENU_DIAG:
            if (_ui_diagEnter() == 0)
                tl->view = VIEW_DIAG;
            break;
#ifdef CONFIG_SCRIPT
        case MENU_SCRIPTS:
            if (_ui_scriptsEnter() == 0)
                tl->view = VIEW_SCRIPTS;
            break;
#endif
#ifdef CONFIG_NET_TOOLS
        case MENU_PING:
        case MENU_HEARD:
            if (_ui_netToolsEnter() == 0)
                tl->view = (tl->menu == MENU_PING) ? VIEW_PING : VIEW_HEARD;
            break;
#ifdef CONFIG_NET_SERVICES
        case MENU_REMOTE:
            if (_ui_netToolsEnter() == 0)
                tl->view = VIEW_REMOTE;
            break;
        case MENU_ADDRESSES:
            tl->selected = 0;
            tl->view = VIEW_ADDRESSES;
            break;
#endif
#endif
#ifdef CONFIG_NET_CLIENTS
        case MENU_WEB:
            if (_ui_browserEnter() == 0)
                tl->view = VIEW_WEB;
            break;
        case MENU_TERMINAL:
        case MENU_IRC:
            if (_ui_terminalEnter(tl->menu == MENU_IRC) == 0)
                tl->view = VIEW_TERMINAL;
            break;
#endif
#ifdef CONFIG_FIELD_TOOLS
        case MENU_FIELD:
            if (_ui_fieldEnter() == 0)
                tl->view = VIEW_FIELD;
            break;
#endif
#ifdef CONFIG_DMR
        case MENU_DMR_CALL:
            _ui_dmrCallEnter();
            tl->view = VIEW_DMR_CALL;
            break;
#endif
        default:
            tl->group = (tl->menu == MENU_RF) ? FORMULA_RF : FORMULA_UNITS;
            tl->listSel = 0;
            tl->view = VIEW_LIST;
            break;
    }

    return true;
}

static void listKey(const kbd_msg_t msg)
{
    if (msg.keys & KEY_ESC) {
        tl->view = VIEW_MENU;
        return;
    }

    tl->listSel = moveSelection(tl->listSel, groupCount(tl->group), msg);
    if (msg.keys & KEY_ENTER)
        openForm(groupFormula(tl->group, tl->listSel));
}

/*
 * ESC in a text: a short press deletes the character before the cursor;
 * held, it leaves, after putting that character back.
 */
static bool escText(struct textEdit *te, const kbd_msg_t msg)
{
    if (!msg.long_press) {
        tl->undo.te = NULL;
        if (te->cursor > 0) {
            tl->undo = (struct escUndo){
                .te = te,
                .cursor = te->cursor,
                .c = te->buf[te->cursor - 1],
                .dirty = te->dirty,
            };
        }
        textedit_backspace(te);
        return true;
    }

    struct escUndo *u = &tl->undo;
    if ((u->te == te) && (te->cursor == (u->cursor - 1))) {
        textedit_insert(te, u->c);
        te->dirty = u->dirty;
    }
    u->te = NULL;
    return false;
}

/*
 * Calculator
 */

static void calcToken(void)
{
    const long long now = getTick();
    struct textEdit *te = &tl->text;

    if (tl->tokenOpen && ((now - tl->lastTap) < input_longPressMs())) {
        for (size_t i = 0; i < tl->tokenLen; i++)
            textedit_backspace(te);
        tl->token = (uint8_t)((tl->token + 1) % ARRAY_SIZE(calcTokens));
    } else {
        textedit_commit(te);
        tl->token = 0;
    }

    const char *token = calcTokens[tl->token];
    tl->tokenLen = 0;
    for (; *token != '\0'; token++) {
        if (textedit_insert(te, *token) == 0)
            tl->tokenLen++;
    }
    tl->tokenOpen = true;
    tl->lastTap = now;
}

static void calcEvaluate(void)
{
    double value;

    textedit_commit(&tl->text);
    switch (calc_eval(tl->textBuf, tl->ans, &value)) {
        case 0:
            tl->ans = value;
            calc_format(tl->calcResult, value, CALC_DIGITS);
            tl->note = NULL;
            break;
        case -EDOM:
            tl->note = "Not a number";
            break;
        default:
            tl->note = "Syntax error";
            break;
    }
}

static void calcKey(const kbd_msg_t msg)
{
    struct textEdit *te = &tl->text;
    const bool hash = input_isCharPressed(msg)
                   && (input_getPressedChar(msg) == KEY_HASH_INDEX);

    if (!hash)
        tl->tokenOpen = false;

    if (msg.keys & KEY_ESC) {
        if (!escText(te, msg))
            tl->view = VIEW_MENU;
        return;
    }
    if (msg.long_press)
        return;

    tl->note = NULL;
    if (msg.keys & KEY_ENTER) {
        calcEvaluate();
    } else if ((msg.keys & KEY_UP) || (msg.keys & KEY_LEFT)) {
        textedit_move(te, false);
    } else if ((msg.keys & KEY_DOWN) || (msg.keys & KEY_RIGHT)) {
        textedit_move(te, true);
    } else if (hash) {
        calcToken();
    } else if (input_isCharPressed(msg)) {
        const uint8_t key = input_getPressedChar(msg);
        if (key == KEY_STAR_INDEX) {
            textedit_tap(te, key, calcOperators, getTick(),
                         input_longPressMs());
        } else if (key < KEY_STAR_INDEX) {
            textedit_commit(te);
            textedit_insert(te, (char)('0' + key));
        }
    }
}

/*
 * Ciphers
 */

static void cipherKey(const kbd_msg_t msg)
{
    struct textEdit *te = cipherText();

    if (msg.keys & KEY_ESC) {
        if ((te == NULL) || !escText(te, msg)) {
            tl->view = VIEW_MENU;
            return;
        }
        computeCipher();
        return;
    }
    if (msg.long_press)
        return;

    const uint8_t rows = CIPHER_ROWS;
    if ((msg.keys & KEY_UP) || (msg.keys & KEY_DOWN)) {
        if (te != NULL)
            textedit_commit(te);
        do {
            tl->selected = moveSelection(tl->selected, rows, msg);
        } while ((tl->selected == ROW_KEY) && !cipher_hasKey(tl->cipher));
        return;
    }

    if (tl->selected == ROW_KIND) {
        // Enter or Right the next cipher, Left the previous; # the mode
        if ((msg.keys & KEY_ENTER) || (msg.keys & KEY_RIGHT))
            tl->cipher = (uint8_t)((tl->cipher + 1) % CIPHER_COUNT);
        else if (msg.keys & KEY_LEFT)
            tl->cipher =
                (uint8_t)((tl->cipher + CIPHER_COUNT - 1) % CIPHER_COUNT);
        else if (input_isCharPressed(msg)
                 && (input_getPressedChar(msg) == KEY_HASH_INDEX))
            tl->decode = !tl->decode;
        computeCipher();
        return;
    }

    if ((te != NULL) && input_isCharPressed(msg)) {
        const uint8_t key = input_getPressedChar(msg);
        if (key <= KEY_HASH_INDEX)
            textedit_tap(te, key, textSymbols[key], getTick(),
                         input_longPressMs());
        computeCipher();
    }
}

/*
 * Forms: the inputs, then the outputs, one row each
 */

static size_t formRows(void)
{
    return tl->formula->inputCount + tl->formula->outputCount;
}

static void commitNumber(void)
{
    double value;

    if (!tl->editing)
        return;

    tl->editing = false;
    if ((tl->number[0] == '\0') || (calc_eval(tl->number, 0, &value) != 0)) {
        tl->note = "Bad number";
        return;
    }

    tl->in[tl->selected] = value;
    computeForm();
}

static void typeNumber(const uint8_t key)
{
    size_t len = strlen(tl->number);

    if (!tl->editing) {
        tl->editing = true;
        tl->number[0] = '\0';
        len = 0;
    }

    if (key == KEY_HASH_INDEX) {
        // '#' changes the sign
        if (tl->number[0] == '-') {
            memmove(tl->number, tl->number + 1, len);
        } else if (len < NUMBER_MAX) {
            memmove(tl->number + 1, tl->number, len + 1);
            tl->number[0] = '-';
        }
        return;
    }

    if (len < NUMBER_MAX) {
        tl->number[len] = (key == KEY_STAR_INDEX) ? '.' : (char)('0' + key);
        tl->number[len + 1] = '\0';
    }
}

static void cycleChoice(const bool back)
{
    const size_t n = formula_choiceCount(tl->formula, tl->selected);
    const size_t cur = (size_t)tl->in[tl->selected];

    tl->in[tl->selected] = (double)(back ? ((cur + n - 1) % n) :
                                           ((cur + 1) % n));
    computeForm();
}

static void formKey(const kbd_msg_t msg)
{
    const struct formula *f = tl->formula;
    const bool input = tl->selected < f->inputCount;
    const bool choice = input
                     && (f->inputs[tl->selected].kind == FORMULA_CHOICE);

    if (msg.keys & KEY_ESC) {
        if (msg.long_press || !tl->editing) {
            tl->editing = false;
            tl->view = VIEW_LIST;
            return;
        }
        const size_t len = strlen(tl->number);
        if (len == 0)
            tl->editing = false;
        else
            tl->number[len - 1] = '\0';
        return;
    }
    if (msg.long_press)
        return;

    if ((msg.keys & KEY_UP) || (msg.keys & KEY_DOWN)) {
        commitNumber();
        tl->selected = moveSelection(tl->selected, formRows(), msg);
        return;
    }

    if (choice) {
        const bool back = (msg.keys & KEY_LEFT)
                       || (input_isCharPressed(msg)
                           && (input_getPressedChar(msg) == KEY_STAR_INDEX));
        if (back || (msg.keys & (KEY_ENTER | KEY_RIGHT))
            || input_isCharPressed(msg))
            cycleChoice(back);
        return;
    }

    if (!input)
        return;

    if (msg.keys & KEY_ENTER) {
        commitNumber();
    } else if (input_isCharPressed(msg)) {
        const uint8_t key = input_getPressedChar(msg);
        if (key <= KEY_HASH_INDEX)
            typeNumber(key);
    }
}

int _ui_toolsHelp(void)
{
    if (tl == NULL)
        return -ENOENT;
#ifdef CONFIG_FIELD_TOOLS
    if (tl->view == VIEW_FIELD)
        return _ui_fieldHelp();
#endif
    if (tl->view != VIEW_MENU)
        return -ENOENT;

    const char *name = menuNames[tl->menu];
    const char *text = _ui_menuHelpText(TOOLS, name);

    return (text != NULL) ? _ui_helpShowText(name, text) : -ENOENT;
}

bool _ui_toolsKey(const kbd_msg_t msg, bool *sync_rtx)
{
    (void)sync_rtx;
    if (msg.keys == 0)
        return true;

    switch (tl->view) {
        case VIEW_MENU:
            return menuKey(msg);
        case VIEW_LIST:
            listKey(msg);
            break;
        case VIEW_CALC:
            calcKey(msg);
            break;
        case VIEW_CIPHER:
            cipherKey(msg);
            break;
        case VIEW_DIAG:
            if (_ui_diagKey(msg))
                break;
            _ui_diagExit();
            tl->view = VIEW_MENU;
            break;
#ifdef CONFIG_SCRIPT
        case VIEW_SCRIPTS:
            if (_ui_scriptsKey(msg))
                break;
            _ui_scriptsExit();
            tl->view = VIEW_MENU;
            break;
#endif
#ifdef CONFIG_NET_TOOLS
        case VIEW_PING:
        case VIEW_HEARD:
            if ((tl->view == VIEW_PING) ? _ui_pingKey(msg) : _ui_heardKey(msg))
                break;
            _ui_netToolsExit();
            tl->view = VIEW_MENU;
            break;
#ifdef CONFIG_NET_SERVICES
        case VIEW_REMOTE:
            if (_ui_remoteKey(msg))
                break;
            _ui_netToolsExit();
            tl->view = VIEW_MENU;
            break;
        case VIEW_ADDRESSES:
            addressesKey(msg);
            break;
#endif
#endif
#ifdef CONFIG_NET_CLIENTS
        case VIEW_WEB:
            if (_ui_browserKey(msg))
                break;
            _ui_browserExit();
            tl->view = VIEW_MENU;
            break;
        case VIEW_TERMINAL:
            if (_ui_terminalKey(msg))
                break;
            _ui_terminalExit();
            tl->view = VIEW_MENU;
            break;
#endif
#ifdef CONFIG_FIELD_TOOLS
        case VIEW_FIELD:
            if (!_ui_fieldKey(msg, sync_rtx)) {
                if (tl->direct)
                    return false;
                tl->view = VIEW_MENU;
            }
            break;
#endif
#ifdef CONFIG_DMR
        case VIEW_DMR_CALL:
            if (!_ui_dmrCallKey(msg, sync_rtx))
                tl->view = VIEW_MENU;
            break;
#endif
        default:
            formKey(msg);
            break;
    }

    return true;
}

/*
 * Drawing
 */

static void drawTitle(const char *title)
{
    _ui_printFitted(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
                    theme_color(THEME_TEXT), _ui_lineWidth(), "%s", title);
}

static void drawBottom(const char *hint)
{
    gfx_print(layout.bottom_pos, layout.bottom_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "%s",
              (tl->note != NULL) ? tl->note : hint);
}

/*
 * One row: left text, and right text kept whole on the right.
 */
void _ui_toolsRow(const point_t pos, const bool selected, const char *left,
                  const char *right)
{
    const color_t color = selected ? theme_color(THEME_BACKGROUND) :
                                     theme_color(THEME_TEXT);
    const uint16_t width = _ui_lineWidth();
    const uint16_t rightWidth = gfx_getTextWidth(layout.menu_font, right);
    char text[ROW_MAX];

    if (selected) {
        const point_t rect = { 0, (int16_t)(pos.y - layout.menu_h + 3) };
        gfx_drawRect(rect, CONFIG_SCREEN_WIDTH, layout.menu_h,
                     theme_color(THEME_HIGHLIGHT), true);
    }

    uint16_t leftWidth = width;
    if (right[0] != '\0')
        leftWidth = (width > (rightWidth + 4)) ? (width - rightWidth - 4) : 0;
    const size_t len = gfx_fitText(layout.menu_font, left, leftWidth);
    const size_t n = (len < (ROW_MAX - 1)) ? len : (ROW_MAX - 1);
    memcpy(text, left, n);
    text[n] = '\0';

    gfx_print(pos, layout.menu_font, TEXT_ALIGN_LEFT, color, "%s", text);
    if (right[0] != '\0')
        gfx_print(pos, layout.menu_font, TEXT_ALIGN_RIGHT, color, "%s", right);
}

/*
 * Rows from first, so that selected is shown.
 */
static size_t firstRow(const size_t selected, const size_t count)
{
    const size_t rows = _ui_menuRows();

    if ((count <= rows) || (selected < rows))
        return 0;

    return selected - rows + 1;
}

static void drawMenu(void)
{
    const size_t count = ARRAY_SIZE(menuNames);
    const size_t first = firstRow(tl->menu, count);
    const size_t rows = _ui_menuRows();
    point_t pos = layout.line1_pos;

    drawTitle("Tools");
    for (size_t i = first; (i < count) && (i < (first + rows)); i++) {
        _ui_toolsRow(pos, i == tl->menu, menuNames[i], "");
        pos.y += layout.menu_h;
    }
}

static void drawList(void)
{
    const size_t count = groupCount(tl->group);
    const size_t first = firstRow(tl->listSel, count);
    const size_t rows = _ui_menuRows();
    point_t pos = layout.line1_pos;

    drawTitle(menuNames[(tl->group == FORMULA_RF) ? MENU_RF : MENU_UNITS]);
    for (size_t i = first; (i < count) && (i < (first + rows)); i++) {
        _ui_toolsRow(pos, i == tl->listSel, groupFormula(tl->group, i)->name, "");
        pos.y += layout.menu_h;
    }
}

/*
 * The text with a cursor mark, wrapped over the lines from top to bottom.
 */
static void drawText(const struct textEdit *te, const fontSize_t font,
                     const int16_t top, const int16_t bottom)
{
    const int16_t x = (int16_t)layout.horizontal_pad;
    const uint16_t maxX = CONFIG_SCREEN_WIDTH - layout.horizontal_pad;

    memcpy(tl->window, te->buf, te->cursor);
    tl->window[te->cursor] = CURSOR_MARK;
    memcpy(tl->window + te->cursor + 1, te->buf + te->cursor,
           te->len - te->cursor + 1);

    const int16_t scroll = gfx_scrollOffsetForCursor(
        font, tl->window, te->cursor, (uint16_t)x, maxX, bottom - top);
    const point_t start = {
        x,
        (int16_t)(top + gfx_getFontHeight(font) - scroll),
    };

    gfx_printBufferClipped(start, font, TEXT_ALIGN_LEFT,
                           theme_color(THEME_TEXT), tl->window, maxX, top,
                           bottom);
}

static void drawCalc(void)
{
    const int16_t top = (int16_t)(layout.top_h + 1);
    const int16_t bottom =
        (int16_t)(layout.line3_pos.y - gfx_getFontHeight(layout.menu_font));

    drawTitle("Calculator");
    drawText(&tl->text, layout.menu_font, top, bottom);
    if (tl->calcResult[0] != '\0')
        _ui_printFitted(layout.line3_pos, layout.menu_font, TEXT_ALIGN_RIGHT,
                        theme_color(THEME_TEXT), _ui_lineWidth(), "= %s",
                        tl->calcResult);
    drawBottom("Ent = * op # fn");
}

static void drawCipher(void)
{
    point_t pos = layout.line1_pos;

    drawTitle("Ciphers");
    _ui_toolsRow(pos, tl->selected == ROW_KIND, cipher_name(tl->cipher),
            tl->decode ? "decode" : "encode");
    pos.y += layout.menu_h;
    if (cipher_hasKey(tl->cipher)) {
        _ui_toolsRow(pos, tl->selected == ROW_KEY, "Key", tl->keyBuf);
        pos.y += layout.menu_h;
    }

    // The tail of the text, so the last typed is shown
    const color_t color = (tl->selected == ROW_TEXT) ?
                              theme_color(THEME_BACKGROUND) :
                              theme_color(THEME_TEXT);
    if (tl->selected == ROW_TEXT) {
        const point_t rect = { 0, (int16_t)(pos.y - layout.menu_h + 3) };
        gfx_drawRect(rect, CONFIG_SCREEN_WIDTH, layout.menu_h,
                     theme_color(THEME_HIGHLIGHT), true);
    }
    if (tl->textBuf[0] == '\0')
        gfx_print(pos, layout.menu_font, TEXT_ALIGN_LEFT, color, "Text");
    else
        _ui_printFittedTail(pos, layout.menu_font, TEXT_ALIGN_LEFT, color,
                            _ui_lineWidth(), tl->textBuf);
    pos.y += layout.menu_h;

    const int16_t top = (int16_t)(pos.y - layout.menu_h + 3);
    const int16_t bottom = (int16_t)(CONFIG_SCREEN_HEIGHT - layout.bottom_h);
    const point_t start = {
        (int16_t)layout.horizontal_pad,
        (int16_t)(top + gfx_getFontHeight(layout.message_font)),
    };
    gfx_printBufferClipped(start, layout.message_font, TEXT_ALIGN_LEFT,
                           theme_color(THEME_TEXT), tl->result,
                           CONFIG_SCREEN_WIDTH - layout.horizontal_pad, top,
                           bottom);
    drawBottom((tl->selected == ROW_KIND) ? "Ent cipher # mode" :
                                            "Up/Dn row, Esc del");
}

static void formValue(char *buf, const size_t size, const size_t row)
{
    const struct formula *f = tl->formula;
    char number[CALC_FORMAT_MAX];

    if (row >= f->inputCount) {
        const size_t out = row - f->inputCount;
        if (!tl->formOk) {
            snprintf(buf, size, "-");
            return;
        }
        calc_format(number, tl->out[out], VALUE_DIGITS);
        snprintf(buf, size, "%s %s", number, formula_outputUnit(f, out));
        return;
    }

    const struct formulaInput *in = &f->inputs[row];
    if (in->kind == FORMULA_CHOICE) {
        snprintf(buf, size, "%s",
                 formula_choiceName(f, row, (size_t)tl->in[row]));
        return;
    }

    if (tl->editing && (row == tl->selected))
        snprintf(buf, size, "%s_ %s", tl->number, in->unit);
    else {
        calc_format(number, tl->in[row], VALUE_DIGITS);
        snprintf(buf, size, "%s %s", number, in->unit);
    }
}

static void drawForm(void)
{
    const struct formula *f = tl->formula;
    const size_t count = formRows();
    const size_t first = firstRow(tl->selected, count);
    const size_t rows = _ui_menuRows();
    point_t pos = layout.line1_pos;
    char value[ROW_MAX];

    // An error replaces the title: the rows reach the bottom
    drawTitle((tl->note != NULL) ? tl->note : f->name);
    for (size_t i = first; (i < count) && (i < (first + rows)); i++) {
        const char *label = (i < f->inputCount) ?
                                f->inputs[i].label :
                                formula_outputName(f, i - f->inputCount);
        char name[ROW_MAX];

        // Outputs are marked, so they read as results
        snprintf(name, sizeof(name), "%s%s", (i < f->inputCount) ? "" : "= ",
                 label);
        formValue(value, sizeof(value), i);
        _ui_toolsRow(pos, i == tl->selected, name, value);
        pos.y += layout.menu_h;
    }
}

void _ui_drawTools(void)
{
    gfx_clearScreen();
    if (tl == NULL)
        return;

    switch (tl->view) {
        case VIEW_MENU:
            drawMenu();
            break;
        case VIEW_LIST:
            drawList();
            break;
        case VIEW_CALC:
            drawCalc();
            break;
        case VIEW_CIPHER:
            drawCipher();
            break;
        case VIEW_DIAG:
            _ui_drawDiag();
            break;
#ifdef CONFIG_SCRIPT
        case VIEW_SCRIPTS:
            _ui_drawScripts();
            break;
#endif
#ifdef CONFIG_NET_TOOLS
        case VIEW_PING:
            _ui_drawPing();
            break;
        case VIEW_HEARD:
            _ui_drawHeard();
            break;
#ifdef CONFIG_NET_SERVICES
        case VIEW_REMOTE:
            _ui_drawRemote();
            break;
        case VIEW_ADDRESSES:
            _ui_drawNetOverview(tl->selected);
            break;
#endif
#endif
#ifdef CONFIG_NET_CLIENTS
        case VIEW_WEB:
            _ui_drawBrowser();
            break;
        case VIEW_TERMINAL:
            _ui_drawTerminal();
            break;
#endif
#ifdef CONFIG_FIELD_TOOLS
        case VIEW_FIELD:
            _ui_drawField();
            break;
#endif
#ifdef CONFIG_DMR
        case VIEW_DMR_CALL:
            _ui_drawDmrCall();
            break;
#endif
        default:
            drawForm();
            break;
    }
}

#endif // CONFIG_TOOLS
