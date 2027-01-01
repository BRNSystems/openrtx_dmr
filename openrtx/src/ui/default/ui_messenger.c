/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_SMS_HISTORY

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/datetime.h"
#include "core/fs.h"
#include "core/graphics.h"
#include "core/input.h"
#include "core/msg_contacts.h"
#include "core/msg_crypt.h"
#include "core/state.h"
#include "core/utils.h"
#include "rtx/rtx.h"
#include "ui/ui_default.h"
#include "ui/ui_strings.h"
#ifdef CONFIG_SSTV
#include "core/screenshot.h"
#include "core/sstv_image.h"
#include "core/sstv_file.h"
#endif

/*
 * The messenger's screens around the compose, inbox and read screens of
 * ui.c: contacts, picking a recipient or a quick text, actions on a message,
 * pictures to send over SSTV, and confirmations.
 */

#define PICTURES_MAX 32U ///< Pictures listed, at most.
#define NOTICE_MARGIN 8  ///< Pixels from the sides to a notice.
#define NOTICE_PAD 4     ///< Pixels around the text of a notice.
#define NOTICE_GAP 2     ///< Pixels cleared around a notice.

/**
 * Actions of the actions screen.
 */
enum msgAction {
    ACT_REPLY = 0,   ///< Answer the message read.
    ACT_ADD_CONTACT, ///< Make its other end a contact.
    ACT_MESSAGE,     ///< Write to the contact.
    ACT_EDIT,        ///< Edit the contact.
    ACT_DELETE,      ///< Delete the contact, after a confirmation.
};

/**
 * What the confirmation screen confirms.
 */
enum msgConfirm {
    CONFIRM_CLEAR = 0, ///< Remove every message.
    CONFIRM_DELETE,    ///< Delete the contact selected.
    CONFIRM_PICTURE,   ///< Send the picture selected.
    CONFIRM_PRIVATE,   ///< Encrypt texts, against the law of most countries.
};

/**
 * Rows of the contact editor.
 */
enum msgEditRow {
    EDIT_NAME = 0,
    EDIT_MODE,
    EDIT_ADDRESS,
#ifdef CONFIG_MSG_CRYPT
    EDIT_KEY,
#endif
    EDIT_SAVE,
    EDIT_ROWS,
};

/**
 * A picture that can be sent.
 */
struct msgPicture {
    char name[FS_NAME_MAX + 1]; ///< File name.
    uint8_t dir;                ///< Index in pictureDirs.
};

/**
 * State of the messenger screens, on the heap while Messages is open.
 */
struct msgView {
    struct msgContacts contacts;    ///< The contacts file.
    struct msgQuick quick;          ///< The quick texts, while picked.
    struct msgPicture *pictures;    ///< Pictures listed, while picked.
    const char *notice;             ///< Shown until the next key, or NULL.
    struct msgContact edit;         ///< Contact being edited.
    int16_t editIndex;              ///< Its index, -1 for a new one.
    uint8_t pictureCount;           ///< Entries of pictures.
    uint8_t actions[4];             ///< Rows of the actions screen.
    uint8_t actionCount;            ///< Entries of actions.
    uint8_t actionsBack;            ///< Screen the actions return to.
    uint8_t contact;                ///< Contact the actions are about.
    uint8_t confirm;                ///< enum msgConfirm.
    uint8_t confirmBack;            ///< Screen the confirmation returns to.
    uint8_t pick[MSG_CONTACTS_MAX]; ///< Contacts offered as recipients.
    uint8_t pickCount;              ///< Entries of pick.
    uint8_t editField;              ///< Row being typed, EDIT_ROWS if none.
};

/// Contact modes, in the order the editor steps through them.
static const uint8_t editModes[] = {
    SMS_TRANSPORT_POCSAG,       SMS_TRANSPORT_RTTY,
    SMS_TRANSPORT_APRS,         SMS_TRANSPORT_M17,
    SMS_TRANSPORT_MESH,         SMS_TRANSPORT_DMR,
    SMS_TRANSPORT_DMR_STANDARD, SMS_TRANSPORT_DMR_ETSI,
    SMS_TRANSPORT_DMR_HYTERA,   SMS_TRANSPORT_DMR_DEFINED,
};

#ifdef CONFIG_SSTV
/// Directories searched for pictures.
static const char *const pictureDirs[] = { SSTV_FILE_DIR, SCREENSHOT_DIR };
#endif

/// The view the list callbacks read: they have no context argument.
static const struct msgView *drawView;

/*
 * The view, allocated with the contacts on first use. NULL when memory is
 * short: the messenger then works without contacts.
 */
static struct msgView *view(ui_state_t *ui_state)
{
    if (ui_state->msg != NULL)
        return ui_state->msg;

    struct msgView *v = calloc(1, sizeof(*v));
    if (v == NULL)
        return NULL;

    if (msgContacts_load(&v->contacts, NULL) < 0)
        msgContacts_free(&v->contacts);
    v->editField = EDIT_ROWS;
    ui_state->msg = v;
    return v;
}

void _ui_msgClose(ui_state_t *ui_state)
{
    struct msgView *v = ui_state->msg;

    if (v == NULL)
        return;

    msgContacts_free(&v->contacts);
    msgQuick_free(&v->quick);
    free(v->pictures);
    free(v);
    ui_state->msg = NULL;
}

const char *_ui_msgTransportName(const uint8_t transport)
{
    switch (transport) {
        case SMS_TRANSPORT_RTTY:
            return currentLanguage->msgModeRtty;
        case SMS_TRANSPORT_APRS:
            return currentLanguage->msgModeAprs;
        case SMS_TRANSPORT_M17:
            return currentLanguage->m17;
        case SMS_TRANSPORT_MESH:
            return currentLanguage->msgModeMesh;
        case SMS_TRANSPORT_WEATHER:
            return "Warning"; // Not in the table: no voice prompt has it
        case SMS_TRANSPORT_DSC:
            return "DSC"; // Likewise
        case SMS_TRANSPORT_BEACON:
            return "Beacon"; // Likewise
        case SMS_TRANSPORT_FLEX:
            return "FLEX"; // Likewise
        case SMS_TRANSPORT_DMR:
            return currentLanguage->dmr;
        case SMS_TRANSPORT_DMR_STANDARD:
            return currentLanguage->msgModeDmrStandard;
        case SMS_TRANSPORT_DMR_ETSI:
            return currentLanguage->msgModeDmrEtsi;
        case SMS_TRANSPORT_DMR_HYTERA:
            return currentLanguage->msgModeDmrHytera;
        case SMS_TRANSPORT_DMR_DEFINED:
            return currentLanguage->msgModeDmrDefined;
        case SMS_TRANSPORT_CW:
            return currentLanguage->msgModeCw;
        case SMS_TRANSPORT_HELL:
            return currentLanguage->msgModeHell;
        case SMS_TRANSPORT_DTMF:
            return currentLanguage->msgModeDtmf;
        case SMS_TRANSPORT_SELCALL:
            return "5-tone call"; // Not in the table either
        default:
            return currentLanguage->msgModePocsag;
    }
}

const char *_ui_msgAddressLabel(const uint8_t transport)
{
    if (transport == SMS_TRANSPORT_APRS)
        return currentLanguage->msgAprsAddressee;
    if (transport == SMS_TRANSPORT_M17)
        return currentLanguage->msgM17Callsign;
    if (sms_history_dmrFormat(transport) >= 0)
        return currentLanguage->msgDmrId;
    if (transport == SMS_TRANSPORT_POCSAG)
        return currentLanguage->msgRic;
    if (transport == SMS_TRANSPORT_MESH)
        return currentLanguage->msgStationId;
    return currentLanguage->msgRecipientId;
}

const char *_ui_msgPeerName(ui_state_t *ui_state,
                            const struct sms_history_entry *entry, char *buf)
{
    msgContacts_peer(entry, buf);

    const struct msgView *v = view(ui_state);
    if (v == NULL)
        return buf;

    const int i = msgContacts_find(&v->contacts, entry->transport, buf);
    return (i >= 0) ? v->contacts.contact[i].name : buf;
}

void _ui_msgTime(const struct sms_history_entry *entry, char *buf,
                 const size_t size)
{
    datetime_t t = { 0 };
    uint16_t year;
    uint8_t month, day, hour, minute;

    buf[0] = '\0';
    if (entry->minutes == 0U)
        return;

    sms_history_date(entry->minutes, &year, &month, &day, &hour, &minute);
    t.year = (uint8_t)(year % 100U);
    t.month = (int8_t)month;
    t.date = (int8_t)day;
    t.hour = (int8_t)hour;
    t.minute = (int8_t)minute;
    t = utcToLocalTime(t, state.settings.utc_timezone);
    snprintf(buf, size, "%02d.%02d.%02d %02d:%02d", t.date, t.month, t.year,
             t.hour, t.minute);
}

void _ui_msgTimeShort(const struct sms_history_entry *entry, char *buf,
                      const size_t size)
{
    enum { DAY = 8, DAY_MONTH = 6, TIME = 9 }; // Of "31.12.26 23:59"
    char when[20];
    char now[20];
    struct sms_history_entry today = { 0 };
    const datetime_t t = state.time;

    today.minutes = sms_history_minutes(2000U + t.year, t.month, t.date,
                                        t.hour, t.minute);
    _ui_msgTime(entry, when, sizeof(when));
    _ui_msgTime(&today, now, sizeof(now));
    if (when[0] == '\0')
        buf[0] = '\0';
    else if (strncmp(when, now, DAY) == 0)
        snprintf(buf, size, "%s", &when[TIME]);
    else
        snprintf(buf, size, "%.*s", (int)DAY_MONTH, when);
}

uint8_t _ui_msgInboxLines(void)
{
    const uint8_t rowsMin = 4; // Below it only one message would fit

    return ((state.settings.msgOneLine != 0) || (_ui_menuRows() < rowsMin)) ?
               1U :
               2U;
}

void _ui_msgNotice(ui_state_t *ui_state, const char *text)
{
    struct msgView *v = view(ui_state);

    if (v != NULL)
        v->notice = text;
}

void _ui_msgDrawNotice(ui_state_t *ui_state)
{
    const struct msgView *v = ui_state->msg;

    if ((v == NULL) || (v->notice == NULL))
        return;

    // A box over the middle of the screen, a gap around it
    const uint16_t width = CONFIG_SCREEN_WIDTH - (2 * NOTICE_MARGIN);
    const uint16_t height = layout.menu_h + (2 * NOTICE_PAD);
    const point_t box = { NOTICE_MARGIN,
                          (int16_t)((CONFIG_SCREEN_HEIGHT - height) / 2) };
    const point_t gap = { (int16_t)(box.x - NOTICE_GAP),
                          (int16_t)(box.y - NOTICE_GAP) };
    const point_t text = { 0,
                           (int16_t)(box.y + NOTICE_PAD + layout.menu_h - 3) };

    gfx_drawRect(gap, width + (2 * NOTICE_GAP), height + (2 * NOTICE_GAP),
                 theme_color(THEME_BACKGROUND), true);
    gfx_drawRect(box, width, height, theme_color(THEME_HIGHLIGHT), true);
    _ui_printFitted(text, layout.menu_font, TEXT_ALIGN_CENTER,
                    theme_color(THEME_BACKGROUND), width - (2 * NOTICE_PAD),
                    "%s", v->notice);
}

void _ui_msgNoticeKey(ui_state_t *ui_state, const kbd_msg_t msg)
{
    struct msgView *v = ui_state->msg;

    if ((v != NULL) && (msg.keys != 0U))
        v->notice = NULL;
}

/*
 * Step a list selection, wrapping around.
 */
static bool listKey(ui_state_t *ui_state, const kbd_msg_t msg,
                    const uint8_t count)
{
    if (count == 0U)
        return false;

    if (msg.keys & (KEY_UP | KNOB_LEFT)) {
        ui_state->menu_selected = (ui_state->menu_selected == 0U) ?
                                      (count - 1U) :
                                      (ui_state->menu_selected - 1U);
        return true;
    }

    if (msg.keys & (KEY_DOWN | KNOB_RIGHT)) {
        ui_state->menu_selected = ((ui_state->menu_selected + 1U) < count) ?
                                      (ui_state->menu_selected + 1U) :
                                      0U;
        return true;
    }

    return false;
}

static void drawTitle(const char *title)
{
    gfx_clearScreen();
    _ui_printFitted(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
                    theme_color(THEME_TEXT), _ui_lineWidth(), "%s", title);
}

static void drawLine(const point_t pos, const char *text)
{
    _ui_printFitted(pos, layout.menu_font, TEXT_ALIGN_CENTER,
                    theme_color(THEME_TEXT), _ui_lineWidth(), "%s", text);
}

void _ui_msgDrawField(const char *label, const char *text, const size_t max)
{
    char shown[MSG_LINE_SIZE];
    const size_t len = strlen(text);

    // A caret where the next character goes, while there is room for one
    snprintf(shown, sizeof(shown), "%s%s", text, (len < max) ? "_" : "");
    drawLine(layout.line2_pos, label);
    _ui_printFittedTail(layout.line3_large_pos, layout.input_font,
                        TEXT_ALIGN_CENTER, theme_color(THEME_TEXT),
                        _ui_lineWidth(), shown);
    gfx_print(layout.bottom_pos, layout.bottom_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "%u/%u", (unsigned)len, (unsigned)max);
}

/*
 * A text that may not fit a line, as the empty state of a screen: centred,
 * broken between words.
 */
static void drawWrapped(const point_t pos, const char *text)
{
    char wrapped[MSG_LINE_SIZE];
    const uint16_t right = CONFIG_SCREEN_WIDTH - layout.horizontal_pad;

    gfx_wrapWords(layout.menu_font, text, wrapped, sizeof(wrapped),
                  right - layout.horizontal_pad);
    gfx_printBufferClipped(pos, layout.menu_font, TEXT_ALIGN_CENTER,
                           theme_color(THEME_TEXT), wrapped, right, 0,
                           CONFIG_SCREEN_HEIGHT - 1);
}

/* -- Contacts -------------------------------------------------------------- */

void _ui_msgContacts(ui_state_t *ui_state)
{
    if (view(ui_state) == NULL)
        return;

    ui_state->menu_selected = 0U;
    state.ui_screen = MSG_CONTACTS;
}

static int contactRow(char *buf, uint8_t max_len, uint8_t index)
{
    if (index > drawView->contacts.count)
        return -1;

    if (index == drawView->contacts.count) {
        snprintf(buf, max_len, "<%s>", currentLanguage->msgNewContact);
        return 0;
    }

    snprintf(buf, max_len, "%s", drawView->contacts.contact[index].name);
    return 0;
}

static int contactMode(char *buf, uint8_t max_len, uint8_t index)
{
    if (index > drawView->contacts.count)
        return -1;

    if (index == drawView->contacts.count) {
        buf[0] = '\0';
        return 0;
    }

    const struct msgContact *c = &drawView->contacts.contact[index];
    snprintf(buf, max_len, "%s", _ui_msgTransportName(c->transport));
    return 0;
}

static void openEditor(ui_state_t *ui_state, const int16_t index,
                       const struct msgContact *from)
{
    struct msgView *v = ui_state->msg;

    memset(&v->edit, 0, sizeof(v->edit));
    v->edit.transport = SMS_TRANSPORT_M17;
    if (from != NULL)
        v->edit = *from;
    v->editIndex = index;
    v->editField = EDIT_ROWS;
    ui_state->menu_selected = (from != NULL) ? EDIT_SAVE : EDIT_NAME;
    state.ui_screen = MSG_CONTACT_EDIT;
}

static void openActions(ui_state_t *ui_state, const uint8_t back,
                        const uint8_t *actions, const uint8_t count)
{
    struct msgView *v = ui_state->msg;

    memcpy(v->actions, actions, count);
    v->actionCount = count;
    v->actionsBack = back;
    ui_state->menu_selected = 0U;
    state.ui_screen = MSG_ACTIONS;
}

static void contactsKey(ui_state_t *ui_state, const kbd_msg_t msg)
{
    struct msgView *v = ui_state->msg;
    const uint8_t rows = (uint8_t)(v->contacts.count + 1U);

    if (listKey(ui_state, msg, rows))
        return;

    if (msg.keys & KEY_ENTER) {
        if (ui_state->menu_selected >= v->contacts.count) {
            if (v->contacts.count >= MSG_CONTACTS_MAX)
                v->notice = currentLanguage->msgListFull;
            else
                openEditor(ui_state, -1, NULL);
            return;
        }

        static const uint8_t actions[] = { ACT_MESSAGE, ACT_EDIT, ACT_DELETE };
        v->contact = ui_state->menu_selected;
        openActions(ui_state, MSG_CONTACTS, actions, ARRAY_SIZE(actions));
    } else if (msg.keys & KEY_ESC) {
        _ui_msgMenuShow(ui_state, SMS_MENU_CONTACTS);
    }
}

static int editRow(char *buf, uint8_t max_len, uint8_t index)
{
    const char *names[EDIT_ROWS] = {
        currentLanguage->msgName,
        currentLanguage->msgMode,
        currentLanguage->msgAddress,
#ifdef CONFIG_MSG_CRYPT
        "Key",
#endif
        currentLanguage->msgSave,
    };

    if (index >= EDIT_ROWS)
        return -1;

    snprintf(buf, max_len, "%s", names[index]);
    return 0;
}

static int editValue(char *buf, uint8_t max_len, uint8_t index)
{
    const struct msgContact *c = &drawView->edit;

    if (index >= EDIT_ROWS)
        return -1;

    switch (index) {
        case EDIT_NAME:
            snprintf(buf, max_len, "%s",
                     (c->name[0] != '\0') ? c->name :
                                            currentLanguage->msgNotSet);
            break;
        case EDIT_MODE:
            snprintf(buf, max_len, "%s", _ui_msgTransportName(c->transport));
            break;
        case EDIT_ADDRESS:
            snprintf(buf, max_len, "%s",
                     (c->address[0] != '\0') ? c->address :
                                               currentLanguage->msgNotSet);
            break;
#ifdef CONFIG_MSG_CRYPT
        case EDIT_KEY:
            snprintf(buf, max_len, "%s",
                     (c->key[0] != '\0') ? c->key : currentLanguage->None);
            break;
#endif
        default:
            buf[0] = '\0';
            break;
    }

    return 0;
}

static void stepMode(struct msgContact *c, const bool up)
{
    size_t i = 0;

    while ((i < ARRAY_SIZE(editModes)) && (editModes[i] != c->transport))
        i++;

    if (up)
        i = (i + 1U) % ARRAY_SIZE(editModes);
    else
        i = (i + ARRAY_SIZE(editModes) - 1U) % ARRAY_SIZE(editModes);

    // An address of the other kind does not carry over
    const bool wasCall = msgContacts_callsignAddress(c->transport);
    c->transport = editModes[i];
    if (wasCall != msgContacts_callsignAddress(c->transport))
        c->address[0] = '\0';
}

static int saveContact(struct msgView *v)
{
    int ret;

    if (v->editIndex >= 0)
        ret = msgContacts_set(&v->contacts, (size_t)v->editIndex, &v->edit);
    else
        ret = msgContacts_add(&v->contacts, &v->edit);

    if (ret < 0)
        return ret;

    ret = msgContacts_save(&v->contacts);
    // Not twice in the list when it is saved again
    if ((ret < 0) && (v->editIndex < 0))
        msgContacts_remove(&v->contacts, v->contacts.count - 1U);

    return ret;
}

/*
 * Save the contact edited and go back to the contacts, or tell what to
 * correct and select its row.
 */
static void saveKey(ui_state_t *ui_state)
{
    struct msgView *v = ui_state->msg;

    if (v->edit.name[0] == '\0') {
        v->notice = currentLanguage->msgNameNeeded;
        ui_state->menu_selected = EDIT_NAME;
        return;
    }

    const int ret = saveContact(v);
    if (ret == -EINVAL) {
        v->notice = currentLanguage->msgCheckAddress;
        ui_state->menu_selected = EDIT_ADDRESS;
        return;
    }
    if (ret < 0) {
        v->notice = currentLanguage->error;
        return;
    }

    // On the contact saved: a new one is the last
    v->notice = currentLanguage->msgSaved;
    ui_state->menu_selected = (v->editIndex >= 0) ?
                                  (uint8_t)v->editIndex :
                                  (uint8_t)(v->contacts.count - 1U);
    state.ui_screen = MSG_CONTACTS;
}

static void typeField(ui_state_t *ui_state, const uint8_t field)
{
    struct msgView *v = ui_state->msg;
    char *buf = (field == EDIT_NAME) ? v->edit.name : v->edit.address;

    v->editField = field;
    ui_state->input_position = (uint8_t)strlen(buf);
    ui_state->last_keypress = 0;
    ui_state->input_set = 0;
}

static void editTypeKey(ui_state_t *ui_state, const kbd_msg_t msg)
{
    struct msgView *v = ui_state->msg;
    const bool name = v->editField == EDIT_NAME;
    char *buf = name ? v->edit.name : v->edit.address;
    const bool call = name || msgContacts_callsignAddress(v->edit.transport);
    const uint8_t max = name ? (MSG_NAME_SIZE - 1U) : (MSG_ADDRESS_SIZE - 1U);

    if (msg.keys & KEY_ENTER) {
        _ui_textInputConfirm(buf);
        v->editField = EDIT_ROWS;
    } else if (msg.keys & KEY_ESC) {
        v->editField = EDIT_ROWS;
    } else if (msg.keys & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT)) {
        _ui_textInputDel(buf);
    } else if (call ? input_isCharPressed(msg) : input_isNumberPressed(msg)) {
        if (call)
            _ui_textInputKeypad(buf, max, msg, !name);
        else
            _ui_numInputKeypad(buf, max, msg);
    }
}

static void editKey(ui_state_t *ui_state, const kbd_msg_t msg)
{
    struct msgView *v = ui_state->msg;

    if (v->editField != EDIT_ROWS) {
        editTypeKey(ui_state, msg);
        return;
    }

    const bool onMode = ui_state->menu_selected == EDIT_MODE;
    if (onMode && (msg.keys & (KEY_LEFT | KEY_RIGHT))) {
        stepMode(&v->edit, (msg.keys & KEY_RIGHT) != 0);
        return;
    }

#ifdef CONFIG_MSG_CRYPT
    if ((ui_state->menu_selected == EDIT_KEY)
        && (msg.keys & (KEY_LEFT | KEY_RIGHT | KEY_ENTER))) {
        msgCrypt_nextKey(v->edit.key, (msg.keys & KEY_LEFT) == 0);
        return;
    }
#endif

    if (listKey(ui_state, msg, EDIT_ROWS))
        return;

    if (msg.keys & KEY_ENTER) {
        switch (ui_state->menu_selected) {
            case EDIT_NAME:
            case EDIT_ADDRESS:
                typeField(ui_state, ui_state->menu_selected);
                break;
            case EDIT_MODE:
                stepMode(&v->edit, true);
                break;
            default:
                saveKey(ui_state);
                break;
        }
    } else if (msg.keys & KEY_ESC) {
        ui_state->menu_selected = 0U;
        state.ui_screen = MSG_CONTACTS;
    }
}

/* -- Actions --------------------------------------------------------------- */

static const char *actionName(const uint8_t action)
{
    switch (action) {
        case ACT_REPLY:
            return currentLanguage->msgReply;
        case ACT_ADD_CONTACT:
            return currentLanguage->msgAddContact;
        case ACT_MESSAGE:
            return currentLanguage->msgMessage;
        case ACT_EDIT:
            return currentLanguage->msgEdit;
        default:
            return currentLanguage->msgDelete;
    }
}

static int actionRow(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= drawView->actionCount)
        return -1;

    snprintf(buf, max_len, "%s", actionName(drawView->actions[index]));
    return 0;
}

static void openConfirm(ui_state_t *ui_state, const uint8_t what,
                        const uint8_t back)
{
    struct msgView *v = ui_state->msg;

    v->confirm = what;
    v->confirmBack = back;
    state.ui_screen = MSG_CONFIRM;
}

/*
 * The message read, as the inbox loaded it.
 */
static const struct sms_history_entry *messageRead(const ui_state_t *ui_state)
{
    return &ui_state->sms_history[ui_state->sms_history_selected];
}

void _ui_msgReadActions(ui_state_t *ui_state)
{
    struct msgView *v = view(ui_state);
    const struct sms_history_entry *e = messageRead(ui_state);
    uint8_t actions[2];
    uint8_t count = 0;
    char peer[MSG_ADDRESS_SIZE];

    // Nobody to answer
    if ((e->transport == SMS_TRANSPORT_WEATHER)
        || (e->transport == SMS_TRANSPORT_DSC)
        || (e->transport == SMS_TRANSPORT_BEACON)
        || (e->transport == SMS_TRANSPORT_FLEX))
        return;

    // Without the view, Enter replies at once, as before
    if (v == NULL) {
        _ui_msgReply(ui_state, e);
        return;
    }

    actions[count++] = ACT_REPLY;
    msgContacts_peer(e, peer);
    if ((msgContacts_modeName(e->transport) != NULL) && (peer[0] != '\0')
        && (msgContacts_find(&v->contacts, e->transport, peer) < 0))
        actions[count++] = ACT_ADD_CONTACT;

    openActions(ui_state, SMS_READ, actions, count);
}

static void runAction(ui_state_t *ui_state, const uint8_t action)
{
    struct msgView *v = ui_state->msg;
    const struct msgContact *c = &v->contacts.contact[v->contact];

    switch (action) {
        case ACT_REPLY:
            _ui_msgReply(ui_state, messageRead(ui_state));
            break;
        case ACT_ADD_CONTACT: {
            struct msgContact n = { 0 };
            msgContacts_peer(messageRead(ui_state), n.address);
            n.transport = messageRead(ui_state)->transport;
            openEditor(ui_state, -1, &n);
            ui_state->menu_selected = EDIT_NAME;
            break;
        }
        case ACT_MESSAGE:
            _ui_msgComposeTo(ui_state, c->transport, c->address);
            break;
        case ACT_EDIT:
            openEditor(ui_state, (int16_t)v->contact, c);
            break;
        default:
            openConfirm(ui_state, CONFIRM_DELETE, MSG_CONTACTS);
            break;
    }
}

static void actionsKey(ui_state_t *ui_state, const kbd_msg_t msg)
{
    struct msgView *v = ui_state->msg;

    if (listKey(ui_state, msg, v->actionCount))
        return;

    if (msg.keys & KEY_ENTER) {
        runAction(ui_state, v->actions[ui_state->menu_selected]);
    } else if (msg.keys & KEY_ESC) {
        state.ui_screen = v->actionsBack;
        ui_state->menu_selected = (v->actionsBack == MSG_CONTACTS) ?
                                      v->contact :
                                      0U;
    }
}

/* -- Picking a recipient or a text ----------------------------------------- */

void _ui_msgPickRecipient(ui_state_t *ui_state)
{
    struct msgView *v = view(ui_state);

    if (v != NULL) {
        v->pickCount = 0;
        for (size_t i = 0; i < v->contacts.count; i++) {
            const uint8_t t = v->contacts.contact[i].transport;
            if (msgContacts_sameNetwork(t, ui_state->sms_transport))
                v->pick[v->pickCount++] = (uint8_t)i;
        }
    }

    // No contact of this mode: type the address
    if ((v == NULL) || (v->pickCount == 0U)) {
        _ui_msgTypeRecipient(ui_state);
        return;
    }

    ui_state->menu_selected = 0U;
    state.ui_screen = MSG_PICK;
}

static int pickRow(char *buf, uint8_t max_len, uint8_t index)
{
    if (index > drawView->pickCount)
        return -1;

    if (index == 0U) {
        snprintf(buf, max_len, "<%s>", currentLanguage->msgTypeAddress);
        return 0;
    }

    const struct msgContact *c =
        &drawView->contacts.contact[drawView->pick[index - 1U]];
    snprintf(buf, max_len, "%s", c->name);
    return 0;
}

static int pickValue(char *buf, uint8_t max_len, uint8_t index)
{
    if (index > drawView->pickCount)
        return -1;

    buf[0] = '\0';
    if (index == 0U)
        return 0;

    const struct msgContact *c =
        &drawView->contacts.contact[drawView->pick[index - 1U]];
    snprintf(buf, max_len, "%s", c->address);
    return 0;
}

static void backToCompose(ui_state_t *ui_state, const uint8_t row)
{
    ui_state->menu_selected = row;
    state.ui_screen = SMS_COMPOSE;
}

static void pickKey(ui_state_t *ui_state, const kbd_msg_t msg)
{
    struct msgView *v = ui_state->msg;

    if (listKey(ui_state, msg, (uint8_t)(v->pickCount + 1U)))
        return;

    if (msg.keys & KEY_ENTER) {
        if (ui_state->menu_selected == 0U) {
            backToCompose(ui_state, SMS_COMPOSE_RECIPIENT);
            _ui_msgTypeRecipient(ui_state);
            return;
        }

        const struct msgContact *c =
            &v->contacts.contact[v->pick[ui_state->menu_selected - 1U]];
        memset(ui_state->new_sms_target, 0, sizeof(ui_state->new_sms_target));
        strncpy(ui_state->new_sms_target, c->address,
                sizeof(ui_state->new_sms_target) - 1U);
        backToCompose(ui_state, SMS_COMPOSE_MESSAGE);
    } else if (msg.keys & KEY_ESC) {
        backToCompose(ui_state, SMS_COMPOSE_RECIPIENT);
    }
}

void _ui_msgPickQuick(ui_state_t *ui_state)
{
    struct msgView *v = view(ui_state);

    if (v == NULL)
        return;

    msgQuick_free(&v->quick);
    if ((msgQuick_load(&v->quick) < 0) || (v->quick.count == 0U)) {
        msgQuick_free(&v->quick);
        v->notice = currentLanguage->msgNoQuickTexts;
        return;
    }

    ui_state->menu_selected = 0U;
    state.ui_screen = MSG_QUICK;
}

static int quickRow(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= drawView->quick.count)
        return -1;

    snprintf(buf, max_len, "%s", drawView->quick.text[index]);
    return 0;
}

static void quickKey(ui_state_t *ui_state, const kbd_msg_t msg)
{
    struct msgView *v = ui_state->msg;

    if (listKey(ui_state, msg, (uint8_t)v->quick.count))
        return;

    if (msg.keys & KEY_ENTER) {
        const size_t max = _ui_msgTextMax(ui_state->sms_transport);
        memset(ui_state->new_sms_text, 0, sizeof(ui_state->new_sms_text));
        strncpy(ui_state->new_sms_text, v->quick.text[ui_state->menu_selected],
                (max < sizeof(ui_state->new_sms_text)) ?
                    max :
                    (sizeof(ui_state->new_sms_text) - 1U));
    }

    if (msg.keys & (KEY_ENTER | KEY_ESC)) {
        msgQuick_free(&v->quick);
        backToCompose(ui_state, (msg.keys & KEY_ENTER) ? SMS_COMPOSE_SEND :
                                                         SMS_COMPOSE_QUICK);
    }
}

/* -- Pictures -------------------------------------------------------------- */

#ifdef CONFIG_SSTV
static bool isBitmap(const char *name)
{
    const size_t len = strlen(name);

    return (len > 4U) && (strcasecmp(name + len - 4U, ".bmp") == 0);
}

static void listPictures(struct msgView *v)
{
    for (uint8_t d = 0; d < ARRAY_SIZE(pictureDirs); d++) {
        struct fsDir *dir;
        struct fsInfo info;

        if (fs_dirOpen(&dir, pictureDirs[d]) < 0)
            continue;

        while ((v->pictureCount < PICTURES_MAX)
               && (fs_dirRead(dir, &info) > 0)) {
            if ((info.type != FS_TYPE_FILE) || !isBitmap(info.name))
                continue;
            struct msgPicture *p = &v->pictures[v->pictureCount++];
            strcpy(p->name, info.name);
            p->dir = d;
        }

        fs_dirClose(dir);
    }
}

void _ui_msgPictures(ui_state_t *ui_state)
{
    struct msgView *v = view(ui_state);

    if (v == NULL)
        return;

    free(v->pictures);
    v->pictureCount = 0;
    v->pictures = malloc(PICTURES_MAX * sizeof(struct msgPicture));
    if (v->pictures != NULL)
        listPictures(v);

    ui_state->menu_selected = 0U;
    state.ui_screen = MSG_PICTURES;
}

static int pictureRow(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= drawView->pictureCount)
        return -1;

    snprintf(buf, max_len, "%s", drawView->pictures[index].name);
    return 0;
}

static void closePictures(ui_state_t *ui_state)
{
    struct msgView *v = ui_state->msg;

    free(v->pictures);
    v->pictures = NULL;
    v->pictureCount = 0;
    _ui_msgMenuShow(ui_state, SMS_MENU_PICTURE);
}

static void picturesKey(ui_state_t *ui_state, const kbd_msg_t msg)
{
    struct msgView *v = ui_state->msg;

    if (listKey(ui_state, msg, v->pictureCount))
        return;

    if ((msg.keys & KEY_ENTER) && (v->pictureCount > 0U))
        openConfirm(ui_state, CONFIRM_PICTURE, MSG_PICTURES);
    else if (msg.keys & KEY_ESC)
        closePictures(ui_state);
}

/*
 * Send the picture selected: the SSTV mode loads and sends it, then the UI
 * returns to the mode in use, as for a message.
 */
static void sendPicture(ui_state_t *ui_state, bool *sync_rtx)
{
    struct msgView *v = ui_state->msg;
    const struct msgPicture *p = &v->pictures[ui_state->menu_selected];

    if (state_rxOnly()) {
        v->notice = currentLanguage->msgNotSent;
        state.ui_screen = MSG_PICTURES;
        return;
    }

    if (sstvImage_queue(pictureDirs[p->dir], p->name) < 0) {
        v->notice = currentLanguage->msgNotSent;
        state.ui_screen = MSG_PICTURES;
        return;
    }

    state.smsReturnMode = state.channel.mode;
    state.channel.mode = OPMODE_SSTV;
    state.smsTxRequest = SMS_TX_REQUEST_SSTV;
    state.txDisable = false;
    *sync_rtx = true;

    _ui_msgClose(ui_state);
    ui_state->menu_selected = 0U;
    state.ui_screen = ui_state->last_main_state;
}
#endif

/* -- Confirmations --------------------------------------------------------- */

void _ui_msgClearInbox(ui_state_t *ui_state)
{
    if (view(ui_state) == NULL)
        return;

    openConfirm(ui_state, CONFIRM_CLEAR, SMS_MENU);
}

#ifdef CONFIG_MSG_CRYPT
void _ui_msgPrivate(ui_state_t *ui_state)
{
    if (state.settings.msgEncrypt != 0)
        state.settings.msgEncrypt = 0;
    else if (view(ui_state) != NULL)
        openConfirm(ui_state, CONFIRM_PRIVATE, SMS_MENU);
}

const char *_ui_msgKeyName(ui_state_t *ui_state, const uint8_t transport,
                           const char *address)
{
    const struct msgView *v = view(ui_state);
    const char *key = NULL;

    if (v != NULL)
        key = msgCrypt_keyOf(&v->contacts, transport, address);

    return (key != NULL) ? key : "";
}
#endif

/*
 * The entry of the menu that a confirmation came from.
 */
static uint8_t confirmItem(const struct msgView *v)
{
#ifdef CONFIG_MSG_CRYPT
    if (v->confirm == CONFIRM_PRIVATE)
        return SMS_MENU_PRIVATE;
#endif
    (void)v;
    return SMS_MENU_CLEAR;
}

static const char *confirmTitle(const struct msgView *v)
{
    switch (v->confirm) {
        case CONFIRM_CLEAR:
            return currentLanguage->msgClearInbox;
        case CONFIRM_DELETE:
            return currentLanguage->msgDelete;
        case CONFIRM_PRIVATE:
            return "Private text";
        default:
            return currentLanguage->msgPicture;
    }
}

static void confirmed(ui_state_t *ui_state, bool *sync_rtx)
{
    struct msgView *v = ui_state->msg;

    switch (v->confirm) {
        case CONFIRM_CLEAR:
            v->notice = (sms_history_default_clear() == 0) ?
                            currentLanguage->msgCleared :
                            currentLanguage->error;
            _ui_msgMenuShow(ui_state, SMS_MENU_CLEAR);
            break;
        case CONFIRM_DELETE:
            msgContacts_remove(&v->contacts, v->contact);
            v->notice = (msgContacts_save(&v->contacts) == 0) ?
                            currentLanguage->msgDeleted :
                            currentLanguage->error;
            // On the contact that took its row
            ui_state->menu_selected = v->contact;
            state.ui_screen = MSG_CONTACTS;
            break;
#ifdef CONFIG_SSTV
        case CONFIRM_PICTURE:
            sendPicture(ui_state, sync_rtx);
            break;
#endif
#ifdef CONFIG_MSG_CRYPT
        case CONFIRM_PRIVATE:
            state.settings.msgEncrypt = 1;
            _ui_msgMenuShow(ui_state, SMS_MENU_PRIVATE);
            break;
#endif
        default:
            break;
    }

    (void)sync_rtx;
}

static void confirmKey(ui_state_t *ui_state, const kbd_msg_t msg,
                       bool *sync_rtx)
{
    struct msgView *v = ui_state->msg;

    if (msg.keys & KEY_ENTER) {
        confirmed(ui_state, sync_rtx);
    } else if (msg.keys & KEY_ESC) {
        state.ui_screen = v->confirmBack;
        if (v->confirmBack == SMS_MENU)
            _ui_msgMenuShow(ui_state, confirmItem(v));
    }
}

static void drawConfirm(const struct msgView *v, const ui_state_t *ui_state)
{
    drawTitle(confirmTitle(v));

#ifdef CONFIG_SSTV
    if (v->confirm == CONFIRM_PICTURE)
        drawLine(layout.line2_pos, v->pictures[ui_state->menu_selected].name);
#endif
    if (v->confirm == CONFIRM_DELETE)
        drawLine(layout.line2_pos, v->contacts.contact[v->contact].name);
    (void)ui_state;
    if (v->confirm == CONFIRM_PRIVATE) {
        drawWrapped(layout.line1_pos, "Encryption is forbidden on amateur "
                                      "bands in most countries.");
        drawLine(layout.bottom_pos, currentLanguage->pressEnterAgain);
        return;
    }

    drawLine(layout.line3_pos, currentLanguage->pressEnterAgain);
}

/*
 * The actions screen is titled with whom its contact or its message is.
 */
static void drawActionsTitle(ui_state_t *ui_state)
{
    const struct msgView *v = ui_state->msg;
    char peer[MSG_ADDRESS_SIZE];

    if (v->actionsBack == MSG_CONTACTS) {
        drawTitle(v->contacts.contact[v->contact].name);
        return;
    }

    const char *name = _ui_msgPeerName(ui_state, messageRead(ui_state), peer);
    drawTitle((name[0] != '\0') ? name : currentLanguage->msgMessage);
}

/* -- Entry points ---------------------------------------------------------- */

bool _ui_msgKey(ui_state_t *ui_state, const kbd_msg_t msg, bool *sync_rtx)
{
    struct msgView *v = ui_state->msg;

    if (v == NULL)
        return false;

    // A key dismisses the notice, and does what it does
    _ui_msgNoticeKey(ui_state, msg);

    switch (state.ui_screen) {
        case MSG_CONTACTS:
            contactsKey(ui_state, msg);
            return true;
        case MSG_CONTACT_EDIT:
            editKey(ui_state, msg);
            return true;
        case MSG_ACTIONS:
            actionsKey(ui_state, msg);
            return true;
        case MSG_PICK:
            pickKey(ui_state, msg);
            return true;
        case MSG_QUICK:
            quickKey(ui_state, msg);
            return true;
#ifdef CONFIG_SSTV
        case MSG_PICTURES:
            picturesKey(ui_state, msg);
            return true;
#endif
        case MSG_CONFIRM:
            confirmKey(ui_state, msg, sync_rtx);
            return true;
        default:
            return false;
    }
}

bool _ui_msgDraw(ui_state_t *ui_state)
{
    struct msgView *v = ui_state->msg;

    if ((v == NULL) || (state.ui_screen < MSG_CONTACTS)
        || (state.ui_screen > MSG_CONFIRM))
        return false;

    drawView = v;
    switch (state.ui_screen) {
        case MSG_CONTACTS:
            drawTitle(currentLanguage->contacts);
            _ui_drawMenuListValue(ui_state, ui_state->menu_selected, contactRow,
                                  contactMode);
            break;
        case MSG_CONTACT_EDIT:
            drawTitle((v->editIndex >= 0) ? currentLanguage->msgEdit :
                                            currentLanguage->msgNewContact);
            if (v->editField == EDIT_NAME) {
                _ui_msgDrawField(currentLanguage->msgName, v->edit.name,
                                 MSG_NAME_SIZE - 1U);
            } else if (v->editField == EDIT_ADDRESS) {
                _ui_msgDrawField(_ui_msgAddressLabel(v->edit.transport),
                                 v->edit.address, MSG_ADDRESS_SIZE - 1U);
            } else {
                _ui_drawMenuListValue(ui_state, ui_state->menu_selected,
                                      editRow, editValue);
            }
            break;
        case MSG_ACTIONS:
            drawActionsTitle(ui_state);
            _ui_drawMenuList(ui_state->menu_selected, actionRow);
            break;
        case MSG_PICK:
            drawTitle(currentLanguage->msgRecipient);
            _ui_drawMenuListValue(ui_state, ui_state->menu_selected, pickRow,
                                  pickValue);
            break;
        case MSG_QUICK:
            drawTitle(currentLanguage->msgQuickText);
            _ui_drawMenuList(ui_state->menu_selected, quickRow);
            break;
#ifdef CONFIG_SSTV
        case MSG_PICTURES:
            drawTitle(currentLanguage->msgPicture);
            if (v->pictureCount == 0U)
                drawWrapped(layout.line2_pos, currentLanguage->msgPictureNone);
            else
                _ui_drawMenuList(ui_state->menu_selected, pictureRow);
            break;
#endif
        case MSG_CONFIRM:
            drawConfirm(v, ui_state);
            break;
        default:
            break;
    }

    _ui_msgDrawNotice(ui_state);
    return true;
}

/*
 * The entries of each page of the Messages menu.
 */
static const uint8_t pageMain[] = {
    SMS_MENU_NEW,
    SMS_MENU_INBOX,
    SMS_MENU_CONTACTS,
#ifdef CONFIG_SSTV
    SMS_MENU_SSTV_PAGE,
#endif
    SMS_MENU_OPTIONS,
};

static const uint8_t pageSstv[] = {
#ifdef CONFIG_SSTV
    SMS_MENU_PICTURE,
    SMS_MENU_SSTV,
    SMS_MENU_SSTV_TX_MODE,
#endif
#ifdef CONFIG_SSTV_RX
    SMS_MENU_SSTV_SPEAKER,
#endif
#ifdef CONFIG_SSTV_SAVE
    SMS_MENU_SSTV_SAVE,
    SMS_MENU_SSTV_KEEP,
    SMS_MENU_SSTV_PICTURES,
#endif
    SMS_MENU_COUNT, // Never shown: keeps the page a valid array
};

static const uint8_t pageOptions[] = {
    SMS_MENU_PTT_TEXT,
    SMS_MENU_REPEAT,
    SMS_MENU_NOTICE,
    SMS_MENU_SOUND,
    SMS_MENU_MODES,
    SMS_MENU_ROWS,
#ifdef CONFIG_MSG_CRYPT
    SMS_MENU_PRIVATE,
#endif
#ifdef CONFIG_M17
    SMS_MENU_MESH_RELAY,
    SMS_MENU_MESH_ACK,
    SMS_MENU_MESH_TTL,
#endif
#if defined(CONFIG_DMR) && defined(CONFIG_GPS)
    SMS_MENU_DMR_POSITION,
#endif
    SMS_MENU_CLEAR,
};

struct msgPage {
    const uint8_t *items;
    uint8_t count;
};

static const struct msgPage pages[MSG_PAGES] = {
    [MSG_PAGE_MAIN] = { pageMain, ARRAY_SIZE(pageMain) },
    [MSG_PAGE_SSTV] = { pageSstv, ARRAY_SIZE(pageSstv) - 1 },
    [MSG_PAGE_OPTIONS] = { pageOptions, ARRAY_SIZE(pageOptions) },
};

/*
 * The entry of the first page that opens a page.
 */
static uint8_t pageEntry(const uint8_t page)
{
#ifdef CONFIG_SSTV
    if (page == MSG_PAGE_SSTV)
        return SMS_MENU_SSTV_PAGE;
#endif
    return SMS_MENU_OPTIONS;
}

void _ui_msgMenuShow(ui_state_t *ui_state, const uint8_t item)
{
    state.ui_screen = SMS_MENU;
    for (uint8_t p = 0; p < MSG_PAGES; p++) {
        for (uint8_t row = 0; row < pages[p].count; row++) {
            if (pages[p].items[row] == item) {
                ui_state->msg_page = p;
                ui_state->menu_selected = row;
                return;
            }
        }
    }

    ui_state->msg_page = MSG_PAGE_MAIN;
    ui_state->menu_selected = 0;
}

uint8_t _ui_msgMenuCount(const ui_state_t *ui_state)
{
    return pages[ui_state->msg_page].count;
}

uint8_t _ui_msgMenuItem(const ui_state_t *ui_state, const uint8_t row)
{
    const struct msgPage *page = &pages[ui_state->msg_page];

    return (row < page->count) ? page->items[row] : SMS_MENU_COUNT;
}

const char *_ui_msgMenuTitle(const ui_state_t *ui_state)
{
    switch (ui_state->msg_page) {
        case MSG_PAGE_SSTV:
            return "SSTV";
        case MSG_PAGE_OPTIONS:
            return currentLanguage->settings;
        default:
            return currentLanguage->msgMessages;
    }
}

bool _ui_msgMenuBack(ui_state_t *ui_state)
{
    if (ui_state->msg_page == MSG_PAGE_MAIN)
        return false;

    _ui_msgMenuShow(ui_state, pageEntry(ui_state->msg_page));
    return true;
}

/* -- Modes of a new message ------------------------------------------------ */

static const uint8_t modesAll[] = {
    SMS_TRANSPORT_RTTY,
    SMS_TRANSPORT_POCSAG,
#ifdef CONFIG_APRS
    SMS_TRANSPORT_APRS,
#endif
#ifdef CONFIG_M17
    SMS_TRANSPORT_M17,
    SMS_TRANSPORT_MESH,
#endif
#ifdef CONFIG_DMR
    SMS_TRANSPORT_DMR,
    SMS_TRANSPORT_DMR_STANDARD,
    SMS_TRANSPORT_DMR_ETSI,
    SMS_TRANSPORT_DMR_HYTERA,
    SMS_TRANSPORT_DMR_DEFINED,
#endif
#ifdef CONFIG_CW
    SMS_TRANSPORT_CW,
    SMS_TRANSPORT_HELL,
    SMS_TRANSPORT_DTMF,
    SMS_TRANSPORT_SELCALL,
#endif
};

// One for each kind of radio on the other end: they fit one screen
static const uint8_t modesShort[] = {
#ifdef CONFIG_DMR
    SMS_TRANSPORT_DMR,
#endif
#ifdef CONFIG_M17
    SMS_TRANSPORT_M17,
    SMS_TRANSPORT_MESH,
#endif
#ifdef CONFIG_APRS
    SMS_TRANSPORT_APRS,
#endif
    SMS_TRANSPORT_POCSAG,
    MSG_MODE_MORE,
};

static const uint8_t modesMore[] = {
#ifdef CONFIG_DMR
    SMS_TRANSPORT_DMR_STANDARD,
    SMS_TRANSPORT_DMR_ETSI,
    SMS_TRANSPORT_DMR_HYTERA,
    SMS_TRANSPORT_DMR_DEFINED,
#endif
    SMS_TRANSPORT_RTTY,
#ifdef CONFIG_CW
    SMS_TRANSPORT_CW,
    SMS_TRANSPORT_HELL,
    SMS_TRANSPORT_DTMF,
    SMS_TRANSPORT_SELCALL,
#endif
};

static const struct msgPage modeLists[MSG_MODES_LISTS] = {
    [MSG_MODES_ALL] = { modesAll, ARRAY_SIZE(modesAll) },
    [MSG_MODES_SHORT] = { modesShort, ARRAY_SIZE(modesShort) },
    [MSG_MODES_MORE] = { modesMore, ARRAY_SIZE(modesMore) },
};

/*
 * Select a mode in a list. False if it is not there.
 */
static bool modesSelect(ui_state_t *ui_state, const uint8_t list,
                        const uint8_t mode)
{
    for (uint8_t row = 0; row < modeLists[list].count; row++) {
        if (modeLists[list].items[row] == mode) {
            ui_state->msg_modes = list;
            ui_state->menu_selected = row;
            return true;
        }
    }

    return false;
}

void _ui_msgModesShow(ui_state_t *ui_state, const uint8_t transport)
{
    const bool all = state.settings.msgAllModes != 0;

    state.ui_screen = SMS_TRANSPORT;
    ui_state->msg_modes = all ? MSG_MODES_ALL : MSG_MODES_SHORT;
    ui_state->menu_selected = 0;
    if (transport == 0)
        return;

    if (!modesSelect(ui_state, ui_state->msg_modes, transport) && !all)
        modesSelect(ui_state, MSG_MODES_MORE, transport);
}

void _ui_msgModesMore(ui_state_t *ui_state)
{
    ui_state->msg_modes = MSG_MODES_MORE;
    ui_state->menu_selected = 0;
}

bool _ui_msgModesBack(ui_state_t *ui_state)
{
    if (ui_state->msg_modes != MSG_MODES_MORE)
        return false;

    return modesSelect(ui_state, MSG_MODES_SHORT, MSG_MODE_MORE);
}

uint8_t _ui_msgModesCount(const ui_state_t *ui_state)
{
    return modeLists[ui_state->msg_modes].count;
}

uint8_t _ui_msgModesItem(const ui_state_t *ui_state, const uint8_t row)
{
    return modeLists[ui_state->msg_modes].items[row];
}

#endif // CONFIG_SMS_HISTORY
