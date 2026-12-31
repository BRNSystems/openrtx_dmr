/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_CPS_EDIT

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/channel_save.h"
#include "core/cps_edit.h"
#include "core/graphics.h"
#include "core/input.h"
#include "core/m17_address.h"
#include "core/scan_list.h"
#include "core/state.h"
#include "core/theme.h"
#include "core/utils.h"
#include "interfaces/cps_io.h"
#include "interfaces/platform.h"
#include "rtx/rtx.h"
#include "ui/ui_default.h"

#define HZ_PER_MHZ 1000000U  ///< Hz in a MHz.
#define BANDS_MAX 2          ///< VHF and UHF.
#define LIST_LIMIT 256       ///< Rows a list shows: menu_selected is 8 bits.
#define ROW_SAVE 0xFF        ///< Row id of the Save entry.
#define ROWS_MAX 21          ///< Rows of the longest form, Save included.
#define DMR_ID_MAX 0xFFFFFFU ///< Highest DMR ID.
#define VALUE_MAX 40         ///< Characters of a value shown.
#define GROUP_MAX 32         ///< IDs of an RX group list.

#if GROUP_MAX != SCAN_LIST_MAX
#error The lists of a channel share a buffer
#endif

/**
 * What the editor shows.
 */
enum editView {
    VIEW_FIELDS = 0, ///< The fields of the record and Save.
    VIEW_VALUE,      ///< A value being stepped or typed.
    VIEW_TEXT,       ///< A name being typed.
    VIEW_MEMBERS,    ///< The channels or IDs of a list.
    VIEW_PICK,       ///< A channel or an ID to add to the list.
    VIEW_DELETE,     ///< The record about to be deleted.
};

/**
 * What the members are.
 */
enum memberList {
    MEMBERS_ZONE = 0, ///< Channels of the zone, written with it.
    MEMBERS_GROUP,    ///< IDs of the channel's RX group list.
    MEMBERS_SCAN,     ///< Channels of the channel's scan list.
};

/**
 * Fields of a channel, in the order shown.
 */
enum channelField {
    CH_NAME = 0,
    CH_MODE,
    CH_RX,
    CH_TX,
    CH_BW,
    CH_POWER,
    CH_RX_ONLY,
    CH_RX_TONE,
    CH_TX_TONE,
    CH_RX_CC,
    CH_TX_CC,
    CH_SLOT,
    CH_CONTACT,
    CH_GROUP_LIST,
    CH_GROUP_IDS,
    CH_RX_CAN,
    CH_TX_CAN,
    CH_M17_CONTACT,
    CH_RX_RAN,
    CH_TX_RAN,
    CH_NXDN_CONTACT,
    CH_SCAN_LIST,
    CH_SCAN_CHANNELS,
    CH_ZONE, ///< Not of the channel: whether it goes into the zone in use.
    CH_FIELDS,
};

/**
 * Fields of a contact.
 */
enum contactField {
    CT_NAME = 0,
    CT_MODE,
    CT_CALL,
    CT_ID,
    CT_TYPE,
    CT_RX_TONE,
    CT_SLOT,
    CT_FIELDS,
};

/**
 * Fields of a zone.
 */
enum zoneField {
    ZN_NAME = 0,
    ZN_CHANNELS,
    ZN_FIELDS,
};

static const uint8_t editModes[] = {
    OPMODE_FM,
#ifdef CONFIG_CW
    OPMODE_CW,
#endif
#ifdef CONFIG_SSTV
    OPMODE_SSTV,
#endif
#ifdef CONFIG_RTTY
    OPMODE_RTTY,
#endif
#ifdef CONFIG_POCSAG
    OPMODE_POCSAG,
#endif
#ifdef CONFIG_OOK
    OPMODE_OOK,
#endif
#ifdef CONFIG_APRS
    OPMODE_APRS,
#endif
#ifdef CONFIG_YSF
    OPMODE_YSF,
#endif
#ifdef CONFIG_SONDE
    OPMODE_SONDE,
#endif
#ifdef CONFIG_DMR
    OPMODE_DMR,    OPMODE_DMR2,
#endif
#ifdef CONFIG_M17
    OPMODE_M17,
#endif
#ifdef CONFIG_NXDN
    OPMODE_NXDN,
#endif
#ifdef CONFIG_DSTAR
    OPMODE_DSTAR,
#endif
#ifdef CONFIG_P25
    OPMODE_P25,
#endif
};

static const char *const modeNames[] = {
    "FM",
#ifdef CONFIG_CW
    "CW",
#endif
#ifdef CONFIG_SSTV
    "SSTV",
#endif
#ifdef CONFIG_RTTY
    "RTTY",
#endif
#ifdef CONFIG_POCSAG
    "POCSAG",
#endif
#ifdef CONFIG_OOK
    "OOK",
#endif
#ifdef CONFIG_APRS
    "APRS",
#endif
#ifdef CONFIG_YSF
    "YSF",
#endif
#ifdef CONFIG_SONDE
    "Sonde",
#endif
#ifdef CONFIG_DMR
    "DMR",    "DMR2",
#endif
#ifdef CONFIG_M17
    "M17",
#endif
#ifdef CONFIG_NXDN
    "NXDN",
#endif
#ifdef CONFIG_DSTAR
    "D-STAR",
#endif
#ifdef CONFIG_P25
    "P25",
#endif
};

static const uint8_t contactModes[] = {
    OPMODE_DMR,
#ifdef CONFIG_M17
    OPMODE_M17,
#endif
};

static const char *const contactModeNames[] = {
    "DMR",
#ifdef CONFIG_M17
    "M17",
#endif
};

static const uint32_t powerLevels[] = {
    CONFIG_TX_POWER_LOW,
    CONFIG_TX_POWER_MID,
    CONFIG_TX_POWER_HIGH,
};

static const char *const powerNames[] = { "Low", "Mid", "High" };
static const char *const bwNames[] = { "12.5 kHz", "25 kHz" };
static const char *const offOn[] = { "Off", "On" };
static const char *const contactSlots[] = { "As channel", "1", "2" };
static const char *const callTypes[] = { "Group", "Private", "All" };

static const struct cpsField channelFields[CH_FIELDS] = {
    [CH_NAME] = { .label = "Name", .type = CPS_FIELD_TEXT },
    [CH_MODE] = { .label = "Mode",
                  .choices = modeNames,
                  .max = ARRAY_SIZE(modeNames) - 1,
                  .type = CPS_FIELD_ENUM },
    [CH_RX] = { .label = "RX freq", .type = CPS_FIELD_FREQ },
    [CH_TX] = { .label = "TX freq", .type = CPS_FIELD_FREQ },
    [CH_BW] = { .label = "Bandwidth",
                .choices = bwNames,
                .max = BW_25,
                .type = CPS_FIELD_ENUM },
    [CH_POWER] = { .label = "Power",
                   .choices = powerNames,
                   .max = ARRAY_SIZE(powerNames) - 1,
                   .type = CPS_FIELD_ENUM },
    [CH_RX_ONLY] = { .label = "RX only",
                     .choices = offOn,
                     .max = 1,
                     .type = CPS_FIELD_ENUM },
    [CH_RX_TONE] = { .label = "RX tone", .type = CPS_FIELD_TONE },
    [CH_TX_TONE] = { .label = "TX tone", .type = CPS_FIELD_TONE },
    [CH_RX_CC] = { .label = "RX colour code",
                   .max = 15,
                   .type = CPS_FIELD_NUMBER },
    [CH_TX_CC] = { .label = "TX colour code",
                   .max = 15,
                   .type = CPS_FIELD_NUMBER },
    [CH_SLOT] = { .label = "Timeslot",
                  .min = 1,
                  .max = 2,
                  .type = CPS_FIELD_NUMBER },
    [CH_CONTACT] = { .label = "Contact",
                     .max = UINT16_MAX,
                     .type = CPS_FIELD_NUMBER },
    [CH_GROUP_LIST] = { .label = "RX group list",
                        .max = UINT8_MAX,
                        .type = CPS_FIELD_NUMBER },
    [CH_GROUP_IDS] = { .label = "Group IDs", .type = CPS_FIELD_NUMBER },
    [CH_RX_CAN] = { .label = "RX CAN", .max = 15, .type = CPS_FIELD_NUMBER },
    [CH_TX_CAN] = { .label = "TX CAN", .max = 15, .type = CPS_FIELD_NUMBER },
    // Contact 0 is none: the destination set for all channels, or broadcast
    [CH_M17_CONTACT] = { .label = "Contact",
                         .max = UINT16_MAX,
                         .type = CPS_FIELD_NUMBER },
    // 0: that of the settings
    [CH_RX_RAN] = { .label = "RX RAN",
                    .max = NXDN_RAN_MAX,
                    .type = CPS_FIELD_NUMBER },
    [CH_TX_RAN] = { .label = "TX RAN",
                    .max = NXDN_RAN_MAX,
                    .type = CPS_FIELD_NUMBER },
    [CH_NXDN_CONTACT] = { .label = "Contact",
                          .max = UINT16_MAX,
                          .type = CPS_FIELD_NUMBER },
    [CH_SCAN_LIST] = { .label = "Scan list",
                       .max = UINT8_MAX,
                       .type = CPS_FIELD_NUMBER },
    [CH_SCAN_CHANNELS] = { .label = "Scan channels", .type = CPS_FIELD_NUMBER },
    [CH_ZONE] = { .label = "Add to zone",
                  .choices = offOn,
                  .max = 1,
                  .type = CPS_FIELD_ENUM },
};

static const struct cpsField contactFields[CT_FIELDS] = {
    [CT_NAME] = { .label = "Name", .type = CPS_FIELD_TEXT },
    [CT_MODE] = { .label = "Mode",
                  .choices = contactModeNames,
                  .max = ARRAY_SIZE(contactModeNames) - 1,
                  .type = CPS_FIELD_ENUM },
    [CT_CALL] = { .label = "Callsign", .type = CPS_FIELD_TEXT },
    [CT_ID] = { .label = "ID",
                .min = 1,
                .max = DMR_ID_MAX,
                .type = CPS_FIELD_NUMBER },
    [CT_TYPE] = { .label = "Call type",
                  .choices = callTypes,
                  .max = ALL,
                  .type = CPS_FIELD_ENUM },
    [CT_RX_TONE] = { .label = "RX tone",
                     .choices = offOn,
                     .max = 1,
                     .type = CPS_FIELD_ENUM },
    [CT_SLOT] = { .label = "Timeslot",
                  .choices = contactSlots,
                  .max = ARRAY_SIZE(contactSlots) - 1,
                  .type = CPS_FIELD_ENUM },
};

static const struct cpsField zoneFields[ZN_FIELDS] = {
    [ZN_NAME] = { .label = "Name", .type = CPS_FIELD_TEXT },
    [ZN_CHANNELS] = { .label = "Channels", .type = CPS_FIELD_NUMBER },
};

static const char *const recordNames[] = { "Channel", "Contact", "Zone" };

/**
 * The record being edited and where the editor is.
 */
static struct {
    uint32_t *members;   ///< Channels or IDs, enum memberList.
    const char *message; ///< Refusal shown until the next key.
    union {
        channel_t ch;
        contact_t ct;
        bankHdr_t zone;
    } rec;                          ///< The record.
    uint32_t before;                ///< Value before the edit, for Esc.
    uint16_t pos;                   ///< Its slot.
    uint16_t memberCount;           ///< Used members.
    uint16_t member;                ///< Selected member.
    uint16_t pick;                  ///< Channel or contact offered to add.
    uint16_t pickEnd;               ///< End of those to choose from, 0: none.
    uint16_t listEnd[3];            ///< End of each list, enum cpsKind.
    uint8_t kind;                   ///< enum cpsKind.
    uint8_t view;                   ///< enum editView.
    uint8_t list;                   ///< enum memberList.
    uint8_t row;                    ///< Selected row.
    uint8_t rowCount;               ///< Rows shown.
    uint8_t rows[ROWS_MAX];         ///< Field ids of the rows.
    char input[CPS_EDIT_INPUT_MAX]; ///< Digits typed.
    char call[M17_ADDRESS_CALL_MAX + 1]; ///< Callsign of an M17 contact.
    bool created;                        ///< A new record.
    bool addZone;    ///< A new channel goes into the zone in use.
    uint8_t back;    ///< Screen it was opened from.
    uint8_t backRow; ///< Its selected row.
} ed;

static size_t radioBands(struct cpsBand *bands)
{
    const hwInfo_t *hw = platform_getHwInfo();
    size_t count = 0;

    if (hw->vhf_band) {
        bands[count].min = hw->vhf_minFreq * HZ_PER_MHZ;
        bands[count].max = hw->vhf_maxFreq * HZ_PER_MHZ;
        count++;
    }
    if (hw->uhf_band) {
        bands[count].min = hw->uhf_minFreq * HZ_PER_MHZ;
        bands[count].max = hw->uhf_maxFreq * HZ_PER_MHZ;
        count++;
    }

    return count;
}

static const struct cpsField *fieldOf(const uint8_t id)
{
    switch (ed.kind) {
        case CPS_KIND_CHANNEL:
            return &channelFields[id];
        case CPS_KIND_CONTACT:
            return &contactFields[id];
        default:
            return &zoneFields[id];
    }
}

static char *nameOf(void)
{
    switch (ed.kind) {
        case CPS_KIND_CHANNEL:
            return ed.rec.ch.name;
        case CPS_KIND_CONTACT:
            return ed.rec.ct.name;
        default:
            return ed.rec.zone.name;
    }
}

/*
 * Text of a CPS_FIELD_TEXT, the longest it can be in max.
 */
static char *textOf(const uint8_t id, size_t *max)
{
    if ((ed.kind == CPS_KIND_CONTACT) && (id == CT_CALL)) {
        *max = M17_ADDRESS_CALL_MAX;
        return ed.call;
    }

    *max = CPS_EDIT_NAME_MAX;
    return nameOf();
}

static int checkText(const uint8_t id, const char *text)
{
    uint8_t address[M17_ADDRESS_SIZE];

    if ((ed.kind == CPS_KIND_CONTACT) && (id == CT_CALL))
        return m17addr_encode(text, address);

    return cpsEdit_checkName(text);
}

/*
 * The members are the IDs of the channel's RX group list, not channels.
 */
static bool membersAreIds(void)
{
    return ed.list == MEMBERS_GROUP;
}

static uint16_t memberMax(void)
{
    switch (ed.list) {
        case MEMBERS_GROUP:
            return GROUP_MAX;
        case MEMBERS_SCAN:
            return SCAN_LIST_MAX;
        default:
            return CPS_EDIT_ZONE_MAX;
    }
}

static void addRow(const uint8_t id)
{
    if (ed.rowCount < ROWS_MAX)
        ed.rows[ed.rowCount++] = id;
}

/*
 * The rows of the record: the fields its mode uses, then Save.
 */
static void buildRows(void)
{
    const uint8_t mode = ed.rec.ch.mode;

    ed.rowCount = 0;
    switch (ed.kind) {
        case CPS_KIND_CHANNEL:
            for (uint8_t id = CH_NAME; id <= CH_RX_ONLY; id++)
                addRow(id);
            if (mode == OPMODE_FM) {
                addRow(CH_RX_TONE);
                addRow(CH_TX_TONE);
            } else if (rtx_isDmrMode(mode)) {
                for (uint8_t id = CH_RX_CC; id <= CH_GROUP_LIST; id++)
                    addRow(id);
                if (ed.rec.ch.groupList_index != 0)
                    addRow(CH_GROUP_IDS);
            } else if (mode == OPMODE_M17) {
                addRow(CH_RX_CAN);
                addRow(CH_TX_CAN);
                addRow(CH_M17_CONTACT);
            } else if (mode == OPMODE_NXDN) {
                addRow(CH_RX_RAN);
                addRow(CH_TX_RAN);
                addRow(CH_NXDN_CONTACT);
            }
            addRow(CH_SCAN_LIST);
            if (ed.rec.ch.scanList_index != 0)
                addRow(CH_SCAN_CHANNELS);
            if (ed.created && state.bank_enabled)
                addRow(CH_ZONE);
            break;

        case CPS_KIND_CONTACT:
            addRow(CT_NAME);
            addRow(CT_MODE);
            if (ed.rec.ct.mode == OPMODE_M17) {
                addRow(CT_CALL);
            } else {
                for (uint8_t id = CT_ID; id < CT_FIELDS; id++)
                    addRow(id);
            }
            break;

        default:
            addRow(ZN_NAME);
            addRow(ZN_CHANNELS);
            break;
    }
    addRow(ROW_SAVE);

    if (ed.row >= ed.rowCount)
        ed.row = ed.rowCount - 1;
}

static uint8_t modeIndex(const uint8_t mode)
{
    for (uint8_t i = 0; i < ARRAY_SIZE(editModes); i++) {
        if (editModes[i] == mode)
            return i;
    }

    return 0;
}

static uint8_t powerIndex(const uint32_t power)
{
    if (power >= CONFIG_TX_POWER_HIGH)
        return 2;

    return (power >= CONFIG_TX_POWER_MID) ? 1 : 0;
}

/*
 * Length of the channel's RX group list, 0 for one that is not stored.
 */
static uint32_t groupSize(const channel_t *ch)
{
#ifdef CONFIG_DMR
    uint32_t ids[GROUP_MAX];
    const int count = cps_readRxGroup(ch->groupList_index, ids, GROUP_MAX);

    return (count > 0) ? (uint32_t)count : 0U;
#else
    (void)ch;
    return 0;
#endif
}

/*
 * Length of the channel's scan list, 0 for one that is not stored.
 */
static uint32_t scanListSize(const channel_t *ch)
{
    uint32_t channels[SCAN_LIST_MAX];
    const int count = scanList_read(ch->scanList_index, channels,
                                    SCAN_LIST_MAX);

    return (count > 0) ? (uint32_t)count : 0U;
}

static uint32_t channelValue(const uint8_t id)
{
    const channel_t *ch = &ed.rec.ch;

    switch (id) {
        case CH_MODE:
            return modeIndex(ch->mode);
        case CH_RX:
            return ch->rx_frequency;
        case CH_TX:
            return ch->tx_frequency;
        case CH_BW:
            return ch->bandwidth;
        case CH_POWER:
            return powerIndex(ch->power);
        case CH_RX_ONLY:
            return ch->rx_only;
        case CH_RX_TONE:
            return cpsEdit_toneValue(ch->fm.rxToneEn, ch->fm.rxToneType,
                                     ch->fm.rxTone);
        case CH_TX_TONE:
            return cpsEdit_toneValue(ch->fm.txToneEn, ch->fm.txToneType,
                                     ch->fm.txTone);
        case CH_RX_CC:
            return ch->dmr.rxColorCode;
        case CH_TX_CC:
            return ch->dmr.txColorCode;
        case CH_SLOT:
            return ch->dmr.dmr_timeslot;
        case CH_CONTACT:
            return ch->dmr.contact_index;
        case CH_GROUP_LIST:
            return ch->groupList_index;
        case CH_GROUP_IDS:
            return groupSize(ch);
        case CH_RX_CAN:
            return ch->m17.rxCan;
        case CH_TX_CAN:
            return ch->m17.txCan;
        case CH_M17_CONTACT:
            return ch->m17.contact_index;
        case CH_RX_RAN:
            return ch->nxdn.rxRan;
        case CH_TX_RAN:
            return ch->nxdn.txRan;
        case CH_NXDN_CONTACT:
            return ch->nxdn.contact_index;
        case CH_SCAN_LIST:
            return ch->scanList_index;
        case CH_SCAN_CHANNELS:
            return scanListSize(ch);
        case CH_ZONE:
            return ed.addZone;
        default:
            return 0;
    }
}

/*
 * A new mode gets the defaults of its own block: the block is a union.
 */
static void setMode(channel_t *ch, const uint8_t mode)
{
    const bool wasDmr = rtx_isDmrMode(ch->mode);

    ch->mode = mode;
    if (mode == OPMODE_M17) {
        memset(&ch->m17, 0, sizeof(ch->m17));
        ch->m17.mode = DIGITAL_VOICE;
    } else if (mode == OPMODE_NXDN) {
        memset(&ch->nxdn, 0, sizeof(ch->nxdn));
    } else if (!rtx_isDmrMode(mode)) {
        memset(&ch->fm, 0, sizeof(ch->fm));
    } else if (!wasDmr) {
        cps_setDmrDefaults(ch);
    }
}

static void setTone(const bool rx, const uint32_t value)
{
    fmInfo_t *fm = &ed.rec.ch.fm;
    bool enabled;
    uint8_t type;
    uint8_t index;

    cpsEdit_toneSet(value, &enabled, &type, &index);
    if (rx) {
        fm->rxToneEn = enabled;
        fm->rxToneType = type;
        fm->rxTone = index;
    } else {
        fm->txToneEn = enabled;
        fm->txToneType = type;
        fm->txTone = index;
    }
}

static void setChannelValue(const uint8_t id, const uint32_t value)
{
    channel_t *ch = &ed.rec.ch;

    switch (id) {
        case CH_MODE:
            setMode(ch, editModes[value]);
            buildRows();
            break;
        case CH_RX:
            ch->rx_frequency = value;
            break;
        case CH_TX:
            ch->tx_frequency = value;
            break;
        case CH_BW:
            ch->bandwidth = value;
            break;
        case CH_POWER:
            ch->power = powerLevels[value];
            break;
        case CH_RX_ONLY:
            ch->rx_only = value;
            break;
        case CH_RX_TONE:
        case CH_TX_TONE:
            setTone(id == CH_RX_TONE, value);
            break;
        case CH_RX_CC:
            ch->dmr.rxColorCode = value;
            break;
        case CH_TX_CC:
            ch->dmr.txColorCode = value;
            break;
        case CH_SLOT:
            ch->dmr.dmr_timeslot = value;
            break;
        case CH_CONTACT:
            ch->dmr.contact_index = value;
            break;
        case CH_GROUP_LIST:
            ch->groupList_index = value;
            buildRows();
            break;
        case CH_RX_CAN:
            ch->m17.rxCan = value;
            break;
        case CH_TX_CAN:
            ch->m17.txCan = value;
            break;
        case CH_M17_CONTACT:
            ch->m17.contact_index = value;
            break;
        case CH_RX_RAN:
            ch->nxdn.rxRan = value;
            break;
        case CH_TX_RAN:
            ch->nxdn.txRan = value;
            break;
        case CH_NXDN_CONTACT:
            ch->nxdn.contact_index = value;
            break;
        case CH_SCAN_LIST:
            ch->scanList_index = value;
            buildRows();
            break;
        case CH_ZONE:
            ed.addZone = (value != 0);
            break;
        default:
            break;
    }
}

/*
 * The ID and the M17 address share their place: a new mode starts anew.
 */
static void setContactMode(contact_t *ct, const uint8_t mode)
{
    if (ct->mode == mode)
        return;

    memset(&ct->info, 0, sizeof(ct->info));
    ct->mode = mode;
    if (mode != OPMODE_M17)
        ct->info.dmr.id = 1;
}

static uint32_t getValue(const uint8_t id)
{
    switch (ed.kind) {
        case CPS_KIND_CHANNEL:
            return channelValue(id);

        case CPS_KIND_CONTACT:
            if (id == CT_MODE)
                return (ed.rec.ct.mode == OPMODE_M17) ? 1 : 0;
            if (id == CT_ID)
                return ed.rec.ct.info.dmr.id;
            if (id == CT_TYPE)
                return ed.rec.ct.info.dmr.contactType;
            if (id == CT_SLOT)
                return cps_contactSlot(&ed.rec.ct);
            return ed.rec.ct.info.dmr.rx_tone;

        default:
            return ed.memberCount;
    }
}

static void setValue(const uint8_t id, const uint32_t value)
{
    switch (ed.kind) {
        case CPS_KIND_CHANNEL:
            setChannelValue(id, value);
            break;

        case CPS_KIND_CONTACT:
            if (id == CT_MODE) {
                setContactMode(&ed.rec.ct, contactModes[value]);
                buildRows();
            } else if (id == CT_ID) {
                ed.rec.ct.info.dmr.id = value;
            } else if (id == CT_TYPE) {
                ed.rec.ct.info.dmr.contactType = value;
            } else if (id == CT_SLOT) {
                cps_setContactSlot(&ed.rec.ct, (uint8_t)value);
            } else {
                ed.rec.ct.info.dmr.rx_tone = value;
            }
            break;

        default:
            break;
    }
}

static uint8_t listScreen(const uint8_t kind)
{
    switch (kind) {
        case CPS_KIND_CHANNEL:
            return MENU_CHANNEL;
        case CPS_KIND_CONTACT:
            return MENU_CONTACTS;
        default:
            return MENU_BANK;
    }
}

/*
 * List row of a slot: the zone list starts with All channels.
 */
static uint8_t listRow(const uint8_t kind, const uint16_t pos)
{
    const uint32_t row = (kind == CPS_KIND_ZONE) ? (pos + 1U) : pos;

    // Finding by name reaches records past the end of the list
    return (row < LIST_LIMIT) ? (uint8_t)row : (LIST_LIMIT - 1U);
}

void _ui_cpsListOpen(const uint8_t kind)
{
    ed.listEnd[kind] = cpsEdit_end(kind, LIST_LIMIT);
}

uint16_t _ui_cpsListEnd(const uint8_t kind)
{
    return ed.listEnd[kind];
}

static void closeEditor(ui_state_t *ui_state)
{
    free(ed.members);
    ed.members = NULL;
    _ui_cpsListOpen(ed.kind);
    ui_state->edit_mode = false;
    ui_state->edit_channel_name = false;
    state.ui_screen = ed.back;
    if (ed.back == listScreen(ed.kind))
        ui_state->menu_selected = listRow(ed.kind, ed.pos);
    else
        ui_state->menu_selected = ed.backRow;
}

static void newRecord(const uint16_t pos)
{
    memset(&ed.rec, 0, sizeof(ed.rec));
    switch (ed.kind) {
        case CPS_KIND_CHANNEL:
            ed.rec.ch = cps_getDefaultChannel();
            ed.rec.ch.power = CONFIG_TX_POWER_LOW;
            snprintf(ed.rec.ch.name, sizeof(ed.rec.ch.name), "Channel %u",
                     pos + 1U);
            break;

        case CPS_KIND_CONTACT:
            ed.rec.ct.mode = OPMODE_DMR;
            ed.rec.ct.info.dmr.id = 1;
            ed.rec.ct.info.dmr.contactType = GROUP;
            snprintf(ed.rec.ct.name, sizeof(ed.rec.ct.name), "Contact %u",
                     pos + 1U);
            break;

        default:
            snprintf(ed.rec.zone.name, sizeof(ed.rec.zone.name), "Zone %u",
                     pos + 1U);
            break;
    }
}

static int readRecord(const uint16_t pos)
{
    switch (ed.kind) {
        case CPS_KIND_CHANNEL: {
            int ret = cps_readChannel(&ed.rec.ch, pos);
            cps_checkTones(&ed.rec.ch);
            return ret;
        }
        case CPS_KIND_CONTACT: {
            const int ret = cps_readContact(&ed.rec.ct, pos);
            if ((ret == 0) && (ed.rec.ct.mode == OPMODE_M17))
                m17addr_decode(ed.rec.ct.info.m17.address, ed.call);
            return ret;
        }
        default: {
            const int ret = cpsEdit_readZone(pos, &ed.rec.zone, ed.members,
                                             CPS_EDIT_ZONE_MAX);
            ed.memberCount = (ret == 0) ? ed.rec.zone.ch_count : 0;
            return ret;
        }
    }
}

/*
 * Open the editor on a slot: the record there, or a new one.
 */
static void openEditor(ui_state_t *ui_state, const uint8_t kind,
                       const uint16_t pos, const uint8_t view)
{
    // The lists of a channel are read when they are opened
    ed.members = NULL;
    ed.list = MEMBERS_ZONE;
    if (kind == CPS_KIND_ZONE) {
        ed.members = malloc(CPS_EDIT_ZONE_MAX * sizeof(*ed.members));
        if (ed.members == NULL)
            return;
    }

    ed.kind = kind;
    ed.pos = pos;
    ed.row = 0;
    ed.member = 0;
    ed.memberCount = 0;
    ed.message = NULL;
    ed.input[0] = '\0';
    ed.call[0] = '\0';
    ed.created = !cpsEdit_used(kind, pos);
    ed.addZone = false;
    ed.back = listScreen(kind);
    ed.backRow = 0;

    if (ed.created || (readRecord(pos) < 0)) {
        ed.created = true;
        newRecord(pos);
    }

    ed.view = view;
    buildRows();
    ui_state->edit_mode = false;
    ui_state->edit_channel_name = false;
    state.ui_screen = CPS_EDIT;
}

#ifdef CONFIG_CHANNEL_TOOLS
/*
 * Remember the screen the editor goes back to, not the list.
 */
static void comeBackTo(const uint8_t screen, const uint8_t row)
{
    ed.back = screen;
    ed.backRow = row;
}

int _ui_cpsSaveTuned(ui_state_t *ui_state, const uint8_t back)
{
    const int slot = cpsEdit_freeSlot(CPS_KIND_CHANNEL);
    if (slot < 0)
        return slot;

    openEditor(ui_state, CPS_KIND_CHANNEL, (uint16_t)slot, VIEW_FIELDS);
    comeBackTo(back, 0);
    state_ownChannel();
    channelSave_tuned(&ed.rec.ch);
    channelSave_name(&ed.rec.ch);
    ed.addZone = state.bank_enabled;
    buildRows();
    return 0;
}

int _ui_cpsSaveContact(ui_state_t *ui_state, const contact_t *contact)
{
    const struct cpsMatch match = { .station = contact, .text = "" };
    const uint8_t back = state.ui_screen;
    const uint8_t row = ui_state->menu_selected;
    uint16_t pos = 0;

    int slot = cps_find(CPS_TABLE_CONTACTS, &match, &pos, UINT16_MAX);
    if (slot == -ENOENT)
        slot = cpsEdit_freeSlot(CPS_KIND_CONTACT);
    if (slot < 0)
        return slot;

    openEditor(ui_state, CPS_KIND_CONTACT, (uint16_t)slot, VIEW_FIELDS);
    comeBackTo(back, row);
    if (ed.created) {
        ed.rec.ct = *contact;
        if (contact->mode == OPMODE_M17)
            m17addr_decode(contact->info.m17.address, ed.call);
        buildRows();
    }
    return 0;
}

void _ui_cpsEditRecord(ui_state_t *ui_state, const uint8_t kind,
                       const uint16_t pos)
{
    openEditor(ui_state, kind, pos, VIEW_FIELDS);
}
#endif

bool _ui_cpsListKey(ui_state_t *ui_state, const kbd_msg_t msg,
                    const uint8_t kind)
{
    if (msg.long_press)
        return false;

    // The zone list starts with All channels, which is not a zone
    uint16_t pos = ui_state->menu_selected;
    if (kind == CPS_KIND_ZONE) {
        if ((pos == 0) && ((msg.keys & (KEY_F1 | KEY_9)) != 0))
            return true;
        pos -= (pos > 0) ? 1 : 0;
    }

    if (msg.keys & KEY_F1) {
        if (cpsEdit_used(kind, pos))
            openEditor(ui_state, kind, pos, VIEW_FIELDS);
        return true;
    }

    if (msg.keys & KEY_1) {
        const int slot = cpsEdit_freeSlot(kind);
        if (slot >= 0)
            openEditor(ui_state, kind, (uint16_t)slot, VIEW_FIELDS);
        return true;
    }

#ifdef CONFIG_CHANNEL_TOOLS
    if ((msg.keys & KEY_2) && (kind == CPS_KIND_CHANNEL)) {
        _ui_cpsSaveTuned(ui_state, MENU_CHANNEL);
        return true;
    }

    if (msg.keys & KEY_0) {
        _ui_findEnter(ui_state, kind);
        return true;
    }
#endif

    if (msg.keys & KEY_9) {
        if (cpsEdit_used(kind, pos))
            openEditor(ui_state, kind, pos, VIEW_DELETE);
        return true;
    }

    return false;
}

static void activeChannelSaved(bool *sync_rtx)
{
    int active = state.channel_index;
    if (state.bank_enabled)
        active = cps_readBankData(state.bank, state.channel_index);

    if ((active >= 0) && (active == ed.pos)) {
        state.channel = ed.rec.ch;
        *sync_rtx = true;
    }
}

/*
 * Check the record and write it: 0, or the error that refused it.
 */
static int saveRecord(bool *sync_rtx)
{
    struct cpsBand bands[BANDS_MAX];
    const size_t count = radioBands(bands);

    int ret = cpsEdit_checkName(nameOf());
    if (ret < 0)
        return ret;

    switch (ed.kind) {
        case CPS_KIND_CHANNEL:
            if (!cpsEdit_inBands(ed.rec.ch.rx_frequency, bands, count)
                || !cpsEdit_inBands(ed.rec.ch.tx_frequency, bands, count))
                return -ERANGE;
            ret = cps_writeChannel(ed.rec.ch, ed.pos);
            if (ret == 0)
                activeChannelSaved(sync_rtx);
            break;

        case CPS_KIND_CONTACT:
            if (ed.rec.ct.mode == OPMODE_M17)
                ret = m17addr_encode(ed.call, ed.rec.ct.info.m17.address);
            if (ret == 0)
                ret = cps_writeContact(ed.rec.ct, ed.pos);
            // The channel in use may call this contact
            if (ret == 0)
                *sync_rtx = true;
            break;

        default:
            ed.rec.zone.ch_count = ed.memberCount;
            ret = cps_writeBank(&ed.rec.zone, ed.members, ed.pos);
            break;
    }

    return ret;
}

/*
 * Edit the RX group list of the channel: other channels may use it too.
 */
static void startGroup(void)
{
#ifdef CONFIG_DMR
    if (ed.members == NULL)
        ed.members = malloc(GROUP_MAX * sizeof(*ed.members));
    if (ed.members == NULL) {
        ed.message = cpsEdit_errorText(-ENOMEM);
        return;
    }

    ed.memberCount = 0;
    const int count = cps_readRxGroup(ed.rec.ch.groupList_index, ed.members,
                                      GROUP_MAX);
    if (count > 0)
        ed.memberCount = (uint16_t)count;

    ed.list = MEMBERS_GROUP;
    ed.member = 0;
    ed.view = VIEW_MEMBERS;
#endif
}

/*
 * Edit the scan list of the channel: other channels may use it too.
 */
static void startScanList(void)
{
    if (ed.members == NULL)
        ed.members = malloc(SCAN_LIST_MAX * sizeof(*ed.members));
    if (ed.members == NULL) {
        ed.message = cpsEdit_errorText(-ENOMEM);
        return;
    }

    ed.memberCount = 0;
    const int count = scanList_read(ed.rec.ch.scanList_index, ed.members,
                                    SCAN_LIST_MAX);
    if (count > 0)
        ed.memberCount = (uint16_t)count;

    ed.list = MEMBERS_SCAN;
    ed.member = 0;
    ed.view = VIEW_MEMBERS;
}

/*
 * Write the scan list, apart from the channel.
 */
static void saveScanList(void)
{
    const int ret = scanList_write(ed.rec.ch.scanList_index, ed.members,
                                   ed.memberCount);
    if (ret < 0) {
        ed.message = cpsEdit_errorText(ret);
        return;
    }

    ed.view = VIEW_FIELDS;
}

/*
 * Write the RX group list, apart from the channel.
 */
static void saveGroup(bool *sync_rtx)
{
#ifdef CONFIG_DMR
    const int ret = cps_writeRxGroup(ed.rec.ch.groupList_index, ed.members,
                                     ed.memberCount);
    if (ret < 0) {
        ed.message = cpsEdit_errorText(ret);
        return;
    }

    *sync_rtx = true;
#else
    (void)sync_rtx;
#endif
    ed.view = VIEW_FIELDS;
}

static void startValue(ui_state_t *ui_state, const uint8_t id)
{
    const struct cpsField *field = fieldOf(id);

    if (field->type == CPS_FIELD_TEXT) {
        memset(ui_state->new_channel_name, 0,
               sizeof(ui_state->new_channel_name));
        size_t max;
        const char *text = textOf(id, &max);
        strncpy(ui_state->new_channel_name, text, max);
        ui_state->input_position = strlen(ui_state->new_channel_name);
        ui_state->input_set = 0;
        ui_state->last_keypress = 0;
        ui_state->edit_channel_name = true;
        ed.view = VIEW_TEXT;
    } else if ((ed.kind == CPS_KIND_ZONE) && (id == ZN_CHANNELS)) {
        ed.member = 0;
        ed.view = VIEW_MEMBERS;
        return;
    } else if ((ed.kind == CPS_KIND_CHANNEL) && (id == CH_GROUP_IDS)) {
        startGroup();
        return;
    } else if ((ed.kind == CPS_KIND_CHANNEL) && (id == CH_SCAN_CHANNELS)) {
        startScanList();
        return;
    } else {
        ed.before = getValue(id);
        ed.input[0] = '\0';
        ed.view = VIEW_VALUE;
    }

    ui_state->edit_mode = true;
}

/*
 * Write the record and leave. A new channel is stored even if its zone does
 * not take it: then the editor stays, to say so, with a stored channel.
 */
static void saveAndClose(ui_state_t *ui_state, bool *sync_rtx)
{
    int ret = saveRecord(sync_rtx);

#ifdef CONFIG_CHANNEL_TOOLS
    if ((ret == 0) && ed.created && (ed.kind == CPS_KIND_CHANNEL)
        && state.bank_enabled && ed.addZone) {
        ed.created = false;
        ret = channelSave_addToZone(state.bank, ed.pos);
        if (ret < 0) {
            buildRows();
            ed.message = (ret == -ENOSPC) ? "Saved, zone full" :
                                            "Saved, not in zone";
            return;
        }
    }
#endif

    if (ret == 0)
        closeEditor(ui_state);
    else
        ed.message = cpsEdit_errorText(ret);
}

static void fieldsKey(ui_state_t *ui_state, const kbd_msg_t msg, bool *sync_rtx)
{
    if (msg.keys & (KEY_UP | KNOB_LEFT)) {
        ed.row = (ed.row == 0) ? (ed.rowCount - 1) : (ed.row - 1);
    } else if (msg.keys & (KEY_DOWN | KNOB_RIGHT)) {
        ed.row = ((ed.row + 1) >= ed.rowCount) ? 0 : (ed.row + 1);
    } else if (msg.keys & KEY_ESC) {
        closeEditor(ui_state);
    } else if (msg.keys & KEY_ENTER) {
        const uint8_t id = ed.rows[ed.row];
        if (id != ROW_SAVE) {
            startValue(ui_state, id);
            return;
        }

        saveAndClose(ui_state, sync_rtx);
    }
}

static void endValue(ui_state_t *ui_state)
{
    ed.view = VIEW_FIELDS;
    ed.input[0] = '\0';
    ui_state->edit_mode = false;
    ui_state->edit_channel_name = false;
}

static void typeChar(const char c)
{
    const size_t len = strlen(ed.input);

    if (len < (sizeof(ed.input) - 1)) {
        ed.input[len] = c;
        ed.input[len + 1] = '\0';
    }
}

/*
 * A contact chosen for the channel brings its timeslot along.
 */
static void takeContactSlot(const uint8_t id)
{
    contact_t ct;

    if ((ed.kind != CPS_KIND_CHANNEL) || (id != CH_CONTACT)
        || (getValue(id) == ed.before)
        || (cps_readContact(&ct, ed.rec.ch.dmr.contact_index) != 0))
        return;

    const uint8_t slot = cps_contactSlot(&ct);
    if (slot != 0)
        ed.rec.ch.dmr.dmr_timeslot = slot;
}

/*
 * Up and Down step the value, digits type one; * types the decimal point
 * of a frequency and # deletes the last character typed.
 */
static void valueKey(ui_state_t *ui_state, const kbd_msg_t msg)
{
    const uint8_t id = ed.rows[ed.row];
    const struct cpsField *field = fieldOf(id);
    const bool typed = (field->type == CPS_FIELD_NUMBER)
                    || (field->type == CPS_FIELD_FREQ);
    struct cpsBand bands[BANDS_MAX];
    const size_t count = radioBands(bands);
    const bool up = (msg.keys & (KEY_UP | KNOB_RIGHT)) != 0;
    const bool down = (msg.keys & (KEY_DOWN | KNOB_LEFT)) != 0;
    const size_t len = strlen(ed.input);

    if ((up || down) && (len == 0)) {
        if (field->type != CPS_FIELD_FREQ) {
            setValue(id, cpsEdit_step(field, getValue(id), up));
            return;
        }

        freq_t freq = getValue(id);
        const uint32_t step = freq_steps[state.step_index];
        const int ret = cpsEdit_stepFreq(&freq, step, up, bands, count);
        if (ret < 0)
            ed.message = cpsEdit_errorText(ret);
        else
            setValue(id, freq);
    } else if (typed && (msg.keys & KEY_HASH)) {
        if (len > 0)
            ed.input[len - 1] = '\0';
    } else if ((field->type == CPS_FIELD_FREQ) && (msg.keys & KEY_STAR)) {
        typeChar('.');
    } else if (typed && input_isCharPressed(msg)) {
        const uint8_t key = input_getPressedChar(msg);
        if (key <= 9)
            typeChar('0' + key);
    } else if (msg.keys & KEY_ESC) {
        if (len > 0) {
            ed.input[0] = '\0';
            return;
        }
        setValue(id, ed.before);
        endValue(ui_state);
    } else if (msg.keys & KEY_ENTER) {
        uint32_t value;
        if (len > 0) {
            const int ret = cpsEdit_parse(field, ed.input, bands, count,
                                          &value);
            if (ret < 0) {
                ed.message = cpsEdit_errorText(ret);
                return;
            }
            setValue(id, value);
        }
        takeContactSlot(id);
        endValue(ui_state);
    }
}

static void textKey(ui_state_t *ui_state, const kbd_msg_t msg)
{
    const uint8_t id = ed.rows[ed.row];
    char *buf = ui_state->new_channel_name;
    size_t max;
    char *text = textOf(id, &max);

    if (msg.keys & KEY_ENTER) {
        _ui_textInputConfirm(buf);
        const int ret = checkText(id, buf);
        if (ret < 0) {
            ed.message = cpsEdit_errorText(ret);
            return;
        }
        memset(text, 0, max + 1U);
        strncpy(text, buf, max);
        endValue(ui_state);
    } else if (msg.keys & KEY_ESC) {
        endValue(ui_state);
    } else if (msg.keys & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT)) {
        _ui_textInputDel(buf);
    } else if (input_isCharPressed(msg)) {
        _ui_textInputKeypad(buf, max, msg, text == ed.call);
    }
}

/*
 * A record that can be added to the members.
 */
static bool pickable(const uint16_t pos)
{
    contact_t ct;

    if (!membersAreIds())
        return cpsEdit_used(CPS_KIND_CHANNEL, pos);

    return (cps_readContact(&ct, pos) == 0) && (ct.name[0] != '\0')
        && (ct.mode != OPMODE_M17);
}

/*
 * Next pickable record after the one offered, or before it, wrapping.
 */
static void stepPick(const bool up)
{
    uint16_t pos = ed.pick;

    for (uint16_t i = 0; i < ed.pickEnd; i++) {
        if (up)
            pos = ((pos + 1U) >= ed.pickEnd) ? 0 : (pos + 1U);
        else
            pos = (pos == 0) ? (ed.pickEnd - 1U) : (pos - 1U);

        if (pickable(pos)) {
            ed.pick = pos;
            return;
        }
    }

    ed.pickEnd = 0;
}

/*
 * Offer the first record. An ID can be typed too, without any contact.
 */
static void startPick(void)
{
    const uint8_t kind = membersAreIds() ? CPS_KIND_CONTACT : CPS_KIND_CHANNEL;

    ed.pickEnd = cpsEdit_end(kind, UINT16_MAX);
    ed.pick = (ed.pickEnd > 0) ? (ed.pickEnd - 1U) : 0;
    stepPick(true);
    if ((ed.pickEnd == 0) && !membersAreIds()) {
        ed.message = "No channels";
        return;
    }

    ed.input[0] = '\0';
    ed.view = VIEW_PICK;
}

/*
 * 1 adds a member after the selected one, 9 removes it, * and # move it.
 * A changed RX group or scan list is written by Enter and dropped by Esc; the
 * channels of a zone are written with the zone.
 */
static void membersKey(const kbd_msg_t msg, bool *sync_rtx)
{
    if ((msg.keys & (KEY_UP | KNOB_LEFT)) && (ed.member > 0)) {
        ed.member--;
    } else if ((msg.keys & (KEY_DOWN | KNOB_RIGHT))
               && ((ed.member + 1U) < ed.memberCount)) {
        ed.member++;
    } else if (msg.keys & KEY_1) {
        if (ed.memberCount >= memberMax())
            ed.message = "List full";
        else
            startPick();
    } else if ((msg.keys & KEY_9) && (ed.memberCount > 0)) {
        cpsEdit_listRemove(ed.members, &ed.memberCount, ed.member);
        if ((ed.member > 0) && (ed.member >= ed.memberCount))
            ed.member--;
    } else if ((msg.keys & (KEY_STAR | KEY_HASH)) && (ed.memberCount > 0)) {
        ed.member = cpsEdit_listMove(ed.members, ed.memberCount, ed.member,
                                     (msg.keys & KEY_STAR) != 0);
    } else if ((msg.keys & KEY_ENTER) && membersAreIds()) {
        saveGroup(sync_rtx);
    } else if ((msg.keys & KEY_ENTER) && (ed.list == MEMBERS_SCAN)) {
        saveScanList();
    } else if (msg.keys & (KEY_ESC | KEY_ENTER)) {
        ed.view = VIEW_FIELDS;
    }
}

/*
 * The value to add: the channel offered, or the ID typed or of the contact
 * offered.
 */
static int pickedValue(uint32_t *value)
{
    contact_t ct;

    if (!membersAreIds()) {
        *value = ed.pick;
        return 0;
    }

    if (ed.input[0] != '\0')
        return cpsEdit_parse(&contactFields[CT_ID], ed.input, NULL, 0, value);
    if ((ed.pickEnd == 0) || (cps_readContact(&ct, ed.pick) != 0))
        return -EINVAL;

    // An ID of 0 would end the stored list
    *value = ct.info.dmr.id;
    return (*value == 0) ? -EINVAL : 0;
}

static void addPicked(void)
{
    const size_t at = (ed.memberCount == 0) ? 0 : (ed.member + 1U);
    uint32_t value;

    int ret = pickedValue(&value);
    if (ret == 0)
        ret = cpsEdit_listInsert(ed.members, &ed.memberCount, memberMax(), at,
                                 value);
    if (ret < 0) {
        ed.message = cpsEdit_errorText(ret);
        return;
    }

    ed.member = at;
    ed.view = VIEW_MEMBERS;
}

static void pickKey(const kbd_msg_t msg)
{
    const size_t len = strlen(ed.input);

    if (msg.keys & KEY_ENTER) {
        addPicked();
    } else if (msg.keys & KEY_ESC) {
        ed.view = VIEW_MEMBERS;
    } else if (msg.keys & (KEY_UP | KNOB_RIGHT | KEY_DOWN | KNOB_LEFT)) {
        ed.input[0] = '\0';
        stepPick((msg.keys & (KEY_UP | KNOB_RIGHT)) != 0);
    } else if (membersAreIds() && (msg.keys & KEY_HASH)) {
        if (len > 0)
            ed.input[len - 1] = '\0';
    } else if (membersAreIds() && input_isCharPressed(msg)) {
        const uint8_t key = input_getPressedChar(msg);
        if (key <= 9)
            typeChar('0' + key);
    }
}

static void deleteKey(ui_state_t *ui_state, const kbd_msg_t msg)
{
    if (msg.keys & KEY_ENTER) {
        const int ret = cpsEdit_delete(ed.kind, ed.pos);
        if (ret < 0) {
            ed.message = cpsEdit_errorText(ret);
            return;
        }
        closeEditor(ui_state);
    } else if (msg.keys & KEY_ESC) {
        closeEditor(ui_state);
    }
}

void _ui_cpsEditKey(ui_state_t *ui_state, const kbd_msg_t msg, bool *sync_rtx)
{
    // A refusal stays on screen until the next key press
    if (msg.keys == 0)
        return;
    ed.message = NULL;

    switch (ed.view) {
        case VIEW_VALUE:
            valueKey(ui_state, msg);
            break;
        case VIEW_TEXT:
            textKey(ui_state, msg);
            break;
        case VIEW_MEMBERS:
            membersKey(msg, sync_rtx);
            break;
        case VIEW_PICK:
            pickKey(msg);
            break;
        case VIEW_DELETE:
            deleteKey(ui_state, msg);
            break;
        default:
            fieldsKey(ui_state, msg, sync_rtx);
            break;
    }
}

static int rowName(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= ed.rowCount)
        return -1;

    const uint8_t id = ed.rows[index];
    snprintf(buf, max_len, "%s",
             (id == ROW_SAVE) ? "Save" : fieldOf(id)->label);
    return 0;
}

static void channelName(const uint32_t pos, char *buf, const size_t size)
{
    channel_t ch;

    if ((cps_readChannel(&ch, pos) == 0) && (ch.name[0] != '\0'))
        snprintf(buf, size, "%s", ch.name);
    else
        snprintf(buf, size, "%lu ?", (unsigned long)(pos + 1U));
}

/*
 * The contact's name after its number; contact 0 of an M17 or NXDN channel is
 * none.
 */
static void addContactName(const uint8_t id, char *buf, const size_t size)
{
    const uint16_t pos = getValue(id);
    const size_t len = strlen(buf);
    contact_t ct;

    if ((id != CH_CONTACT) && (pos == 0))
        snprintf(buf, size, "None");
    else if ((cps_readContact(&ct, pos) == 0) && (len < size))
        snprintf(buf + len, size - len, " %s", ct.name);
}

static int rowValue(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= ed.rowCount)
        return -1;

    const uint8_t id = ed.rows[index];
    const struct cpsField *field = (id == ROW_SAVE) ? NULL : fieldOf(id);
    buf[0] = '\0';

    if (field == NULL)
        return 0;
    if (field->type == CPS_FIELD_TEXT) {
        size_t max;
        snprintf(buf, max_len, "%s", textOf(id, &max));
        return 0;
    }
    if ((index == ed.row) && (ed.view == VIEW_VALUE) && (ed.input[0] != '\0')) {
        snprintf(buf, max_len, "%s_", ed.input);
        return 0;
    }

    cpsEdit_format(field, getValue(id), buf, max_len);

    if ((ed.kind == CPS_KIND_CHANNEL)
        && ((id == CH_CONTACT) || (id == CH_M17_CONTACT)
            || (id == CH_NXDN_CONTACT)))
        addContactName(id, buf, max_len);

    return 0;
}

static int memberName(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= ed.memberCount)
        return -1;

    if (membersAreIds())
        snprintf(buf, max_len, "%lu", (unsigned long)ed.members[index]);
    else
        channelName(ed.members[index], buf, max_len);
    return 0;
}

static void drawTitle(const char *title)
{
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "%s", title);
}

static void drawMessage(void)
{
    if (ed.message == NULL)
        return;

    const point_t origin = { 0, CONFIG_SCREEN_HEIGHT - layout.bottom_h };
    gfx_drawRect(origin, CONFIG_SCREEN_WIDTH, layout.bottom_h,
                 theme_color(THEME_WARNING), true);
    gfx_print(layout.bottom_pos, layout.bottom_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_BACKGROUND), "%s", ed.message);
}

static void drawNameInput(const ui_state_t *ui_state)
{
    const uint16_t width = CONFIG_SCREEN_WIDTH - (layout.horizontal_pad * 2U);
    const uint16_t height =
        (CONFIG_SCREEN_HEIGHT - (layout.top_h + layout.bottom_h)) / 2U;
    const point_t origin = { (CONFIG_SCREEN_WIDTH - width) / 2,
                             (CONFIG_SCREEN_HEIGHT - height) / 2 };
    const uint8_t fontHeight = gfx_getFontHeight(layout.message_font);
    const int16_t textX = origin.x + 2;
    const uint16_t maxX = origin.x + width - 2U;
    const int16_t clipTop = origin.y + 1;
    const int16_t clipBottom = origin.y + height - 1;

    gfx_printLine(1, 4, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                  layout.horizontal_pad, layout.menu_font, TEXT_ALIGN_LEFT,
                  theme_color(THEME_TEXT), "%s",
                  fieldOf(ed.rows[ed.row])->label);
    gfx_drawRect(origin, width, height, theme_color(THEME_TEXT), false);

    const int16_t scroll = gfx_scrollOffsetForCursor(
        layout.message_font, ui_state->new_channel_name,
        ui_state->input_position, textX, maxX, clipBottom - clipTop);
    const point_t start = { textX, clipTop + fontHeight - scroll };

    gfx_printBufferClipped(start, layout.message_font, TEXT_ALIGN_LEFT,
                           theme_color(THEME_TEXT), ui_state->new_channel_name,
                           maxX, clipTop, clipBottom);
}

static void drawCentred(const char *top, const char *middle, const char *bottom)
{
    gfx_print(layout.line1_pos, layout.menu_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "%s", top);
    gfx_print(layout.line2_pos, layout.menu_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "%s", middle);
    gfx_print(layout.line3_pos, layout.menu_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "%s", bottom);
}

static void drawMembers(void)
{
    const bool ids = membersAreIds();
    char title[VALUE_MAX];

    if (ids)
        snprintf(title, sizeof(title), "RX group %u: %u",
                 ed.rec.ch.groupList_index, ed.memberCount);
    else if (ed.list == MEMBERS_SCAN)
        snprintf(title, sizeof(title), "Scan list %u: %u",
                 ed.rec.ch.scanList_index, ed.memberCount);
    else
        snprintf(title, sizeof(title), "Channels %u", ed.memberCount);
    drawTitle(title);

    if (ed.memberCount == 0)
        drawCentred(ids ? "No IDs" : "No channels", "1 adds one",
                    (ed.list != MEMBERS_ZONE) ? "Enter saves" : "");
    else
        _ui_drawMenuList(ed.member, memberName);
}

static void drawPick(void)
{
    char slot[VALUE_MAX];
    char text[VALUE_MAX] = "";
    contact_t ct;

    if (!membersAreIds()) {
        drawTitle("Add channel");
        channelName(ed.pick, text, sizeof(text));
        snprintf(slot, sizeof(slot), "Slot %u", ed.pick + 1U);
        drawCentred(slot, text, "Enter adds");
        return;
    }

    drawTitle("Add ID");
    if (ed.input[0] != '\0') {
        snprintf(text, sizeof(text), "%s_", ed.input);
        drawCentred("ID", text, "Enter adds");
    } else if ((ed.pickEnd > 0) && (cps_readContact(&ct, ed.pick) == 0)) {
        snprintf(slot, sizeof(slot), "%s", ct.name);
        snprintf(text, sizeof(text), "%lu", (unsigned long)ct.info.dmr.id);
        drawCentred(slot, text, "Enter adds");
    } else {
        drawCentred("Type an ID", "", "Enter adds");
    }
}

void _ui_drawCpsEdit(ui_state_t *ui_state)
{
    char title[VALUE_MAX];

    gfx_clearScreen();
    snprintf(title, sizeof(title), "%s %s", ed.created ? "New" : "Edit",
             recordNames[ed.kind]);

    switch (ed.view) {
        case VIEW_TEXT:
            drawTitle(title);
            drawNameInput(ui_state);
            break;

        case VIEW_MEMBERS:
            drawMembers();
            break;

        case VIEW_PICK:
            drawPick();
            break;

        case VIEW_DELETE:
            snprintf(title, sizeof(title), "Delete %s?", recordNames[ed.kind]);
            drawTitle(title);
            drawCentred(nameOf(), "Enter deletes", "Esc keeps");
            break;

        default:
            drawTitle(title);
            _ui_drawMenuListValue(ui_state, ed.row, rowName, rowValue);
            break;
    }

    drawMessage();
}

#endif // CONFIG_CPS_EDIT
