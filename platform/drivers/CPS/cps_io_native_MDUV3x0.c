/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"
#include "core/dcs.h"
#include "wchar.h"
#include <string.h>
#include <strings.h>
#include <errno.h>
#include <stdlib.h>
#include "core/nvmem_access.h"
#include "core/nvmem_device.h"
#include "interfaces/cps_io.h"
#include "core/utils.h"
#include "cps_data_MDUV3x0.h"
#include "drivers/NVM/W25Qx.h"
#ifdef CONFIG_FLASH_FS
#include "core/fs.h"
#include "drivers/CPS/cps_io_fs.h"

/*
 * Where cps_open() found the codeplug: the TYT layout in the raw flash, the
 * files on the volume once migrated (docs/specs/flash-files.md), or nowhere,
 * a volume without the codeplug file, whose blocks are not TYT records:
 * reads answer -ENOENT. Writes to the TYT layout are refused whenever a
 * volume is mounted, also one formatted since cps_open().
 */
enum cpsSource {
    CPS_SOURCE_TYT = 0,
    CPS_SOURCE_FILE,
    CPS_SOURCE_NONE,
};

static enum cpsSource source;
#endif

/*
 * Values of the channel_mode field. The TYT firmware uses analog and digital
 * only; OpenRTX keeps DMR2 channels in the value it leaves unused.
 */
enum mduv3x0ChannelMode {
    MDUV3X0_MODE_ANALOG = 1,  ///< FM.
    MDUV3X0_MODE_DIGITAL = 2, ///< DMR, AMBE+2 voice.
    MDUV3X0_MODE_DMR2 = 3,    ///< DMR2, Codec2 voice: OpenRTX only.
};

#define CONTACT_SLOT_CHANNEL 3U ///< Timeslot of a contact as TYT writes it.

extern const struct nvmDevice eflash;

static const uint32_t zoneBaseAddr       = 0x149E0;  /**< Base address of zones                                 */
static const uint32_t zoneExtBaseAddr    = 0x31000;  /**< Base address of zone extensions                       */
static const uint32_t chDataBaseAddr     = 0x110000; /**< Base address of channel data                          */
static const uint32_t contactBaseAddr    = 0x140000; /**< Base address of contacts                              */
static const uint32_t groupListBaseAddr  = 0x0EC20;  /**< Base address of RX group lists, from dmrconfig        */
static const uint32_t maxNumGroupLists   = 250;      /**< Maximum number of RX group lists                      */
static const uint32_t maxNumChannels     = 3000;     /**< Maximum number of channels in memory                  */
static const uint32_t maxNumZones        = 250;      /**< Maximum number of zones and zone extensions in memory */
static const uint32_t maxNumContacts     = 10000;    /**< Maximum number of contacts in memory                  */

static inline void W25Qx_readData(uint32_t addr, void *buf, size_t len)
{
    nvm_devRead(&eflash, addr, buf, len);
}

/*
 * Sub-audio fields of a TYT channel: 0xFFFF for none, the CTCSS frequency in
 * tenths of Hz as BCD, or a DCS code as three octal digits, one per nibble,
 * tagged in bits 15:14 with 10 (normal) or 11 (inverted). As dmrconfig,
 * md380.c, decode_tone(), https://github.com/sergev/dmrconfig.
 */
#define TONE_NONE        0xFFFFU
#define TONE_TAG_SHIFT   14U
#define TONE_TAG_DCS     2U
#define TONE_TAG_DCS_INV 3U

/*
 * Decode a TYT sub-audio field into a tone type and index.
 *
 * @return true if the field holds a tone this firmware knows.
 */
static bool _decodeTone(const uint16_t css, uint8_t *type, uint8_t *index)
{
    if ((css == 0U) || (css == TONE_NONE))
        return false;

    const uint16_t tag = css >> TONE_TAG_SHIFT;
    if (tag < TONE_TAG_DCS) {
        const uint16_t tone = (uint16_t) bcdToBin(css);
        for (uint8_t i = 0; i < CTCSS_FREQ_NUM; i++) {
            if (ctcss_tone[i] == tone) {
                *type = TONE_CTCSS;
                *index = i;
                return true;
            }
        }

        return false;
    }

    const uint16_t d2 = (css >> 8) & 0xFU;
    const uint16_t d1 = (css >> 4) & 0xFU;
    const uint16_t d0 = css & 0xFU;
    if ((d2 > 7U) || (d1 > 7U) || (d0 > 7U))
        return false;

    const uint16_t code = (uint16_t)((d2 << 6) | (d1 << 3) | d0);
    for (uint8_t i = 0; i < DCS_CODE_NUM; i++) {
        if (dcs_codes[i] == code) {
            *type = (tag == TONE_TAG_DCS_INV) ? TONE_DCS_INV : TONE_DCS;
            *index = i;
            return true;
        }
    }

    return false;
}

/**
 * Used to read channel data from SPI flash into a channel_t struct
 */
static int _readChannelAtAddress(channel_t *channel, uint32_t addr)
{
    mduv3x0Channel_t chData;
    W25Qx_readData(addr, ((uint8_t *) &chData), sizeof(mduv3x0Channel_t));

    // Check if the channel is empty
    #pragma GCC diagnostic ignored "-Waddress-of-packed-member"
    if(wcslen((wchar_t *) chData.name) == 0) return -1;

    switch (chData.channel_mode) {
        case MDUV3X0_MODE_ANALOG:
            channel->mode = OPMODE_FM;
            break;
        case MDUV3X0_MODE_DIGITAL:
            channel->mode = OPMODE_DMR;
            break;
        case MDUV3X0_MODE_DMR2:
            channel->mode = OPMODE_DMR2;
            break;
        default:
            channel->mode = OPMODE_NONE;
            break;
    }

    channel->bandwidth       = (chData.bandwidth == 0) ? 0 : 1;     // Consider 20kHz as 25kHz
    channel->rx_only         = chData.rx_only;
    channel->rx_frequency    = bcdToBin(chData.rx_frequency) * 10;
    channel->tx_frequency    = bcdToBin(chData.tx_frequency) * 10;
    channel->scanList_index  = chData.scan_list_index;
    channel->groupList_index = chData.group_list_index;

    if(chData.power == 3)
    {
        channel->power = CONFIG_TX_POWER_HIGH;
    }
    else if(chData.power == 2)
    {
        channel->power = CONFIG_TX_POWER_MID;
    }
    else
    {
        channel->power = CONFIG_TX_POWER_LOW;
    }

    /*
     * Brutally convert channel name from unicode to char by truncating the most
     * significant byte
     */
    for(uint16_t i = 0; i < 16; i++)
    {
        channel->name[i] = ((char) (chData.name[i] & 0x00FF));
    }

    /* Load mode-specific parameters */
    if(channel->mode == OPMODE_FM)
    {
        uint8_t type = TONE_CTCSS;
        uint8_t index = 0;

        channel->fm.rxToneEn = _decodeTone(chData.ctcss_dcs_receive, &type,
                                           &index);
        channel->fm.rxToneType = type;
        channel->fm.rxTone = index;

        type = TONE_CTCSS;
        index = 0;
        channel->fm.txToneEn = _decodeTone(chData.ctcss_dcs_transmit, &type,
                                           &index);
        channel->fm.txToneType = type;
        channel->fm.txTone = index;

        // TODO: Implement warning screen if tone was not found
    }
    else if (rtx_isDmrMode(channel->mode))
    {
        channel->dmr.contact_index = chData.contact_name_index;
        channel->dmr.dmr_timeslot      = chData.repeater_slot;
        channel->dmr.rxColorCode       = chData.colorcode;
        channel->dmr.txColorCode       = chData.colorcode;
    }

    return 0;
}


/**
 * This function does not apply to address-based codeplugs
 */
int cps_open(char *cps_name)
{
    (void) cps_name;
#ifdef CONFIG_FLASH_FS
    if (cpsFs_check() == 0)
        source = CPS_SOURCE_FILE;
    else if (fs_isMounted())
        source = CPS_SOURCE_NONE;
    else
        source = CPS_SOURCE_TYT;
#endif
    return 0;
}

/**
 * This function does not apply to address-based codeplugs
 */
void cps_close()
{
}

/**
 * This function does not apply to address-based codeplugs
 */
int cps_create(char *cps_name)
{
    (void) cps_name;
    return 0;
}

int cps_readChannel(channel_t *channel, uint16_t pos)
{
#ifdef CONFIG_FLASH_FS
    if (source == CPS_SOURCE_FILE)
        return cpsFs_readChannel(channel, pos);
    if (source == CPS_SOURCE_NONE)
        return -ENOENT;
#endif
    if(pos >= maxNumChannels) return -1;

    memset(channel, 0x00, sizeof(channel_t));

    // Note: pos is 1-based because an empty slot in a zone contains index 0
    uint32_t readAddr = chDataBaseAddr + pos * sizeof(mduv3x0Channel_t);
    return _readChannelAtAddress(channel, readAddr);
}

static bool _encodeBcd(const uint32_t value, uint32_t *bcd)
{
    uint32_t remaining = value;
    uint32_t encoded = 0U;

    for (uint8_t digit = 0U; digit < 8U; digit++) {
        encoded |= (remaining % 10U) << (digit * 4U);
        remaining /= 10U;
    }

    if (remaining != 0U)
        return false;

    *bcd = encoded;
    return true;
}

static bool _encodeTone(const uint8_t type, const uint8_t index,
                        uint16_t *css)
{
    if (!dcs_toneValid(type, index))
        return false;

    if (type == TONE_CTCSS) {
        uint32_t bcd;
        if (!_encodeBcd(ctcss_tone[index], &bcd))
            return false;

        *css = (uint16_t)bcd;
        return true;
    }

    const uint16_t code = dcs_codes[index];
    const uint16_t tag = (type == TONE_DCS_INV) ? TONE_TAG_DCS_INV
                                                : TONE_TAG_DCS;
    *css = (uint16_t)((tag << TONE_TAG_SHIFT) | (((code >> 6) & 7U) << 8)
                      | (((code >> 3) & 7U) << 4) | (code & 7U));
    return true;
}

static int _encodeChannel(const channel_t *channel,
                          mduv3x0Channel_t *channelData)
{
    uint32_t rxFrequency;
    uint32_t txFrequency;

    if ((channel->mode != OPMODE_FM) && !rtx_isDmrMode(channel->mode))
        return -ENOTSUP;
    if ((channel->rx_frequency == 0U) || (channel->tx_frequency == 0U) ||
        (channel->bandwidth > BW_25) ||
        !_encodeBcd(channel->rx_frequency / 10U, &rxFrequency) ||
        !_encodeBcd(channel->tx_frequency / 10U, &txFrequency))
        return -EINVAL;

    bool hasName = false;
    for (size_t i = 0; i < ARRAY_SIZE(channelData->name); i++) {
        const uint8_t value = (uint8_t)channel->name[i];
        channelData->name[i] = value;
        hasName = hasName || (value != 0U);
        if (value == 0U) {
            for (size_t j = i + 1U; j < ARRAY_SIZE(channelData->name); j++)
                channelData->name[j] = 0U;
            break;
        }
    }
    if (!hasName)
        return -EINVAL;

    switch (channel->mode) {
        case OPMODE_FM:
            channelData->channel_mode = MDUV3X0_MODE_ANALOG;
            break;
        case OPMODE_DMR:
            channelData->channel_mode = MDUV3X0_MODE_DIGITAL;
            break;
        default:
            channelData->channel_mode = MDUV3X0_MODE_DMR2;
            break;
    }
    channelData->bandwidth = channel->bandwidth == BW_12_5 ? 0U : 1U;
    channelData->rx_only = channel->rx_only;
    channelData->rx_frequency = rxFrequency;
    channelData->tx_frequency = txFrequency;
    channelData->scan_list_index = channel->scanList_index;
    channelData->group_list_index = channel->groupList_index;
    channelData->power = channel->power >= CONFIG_TX_POWER_HIGH ? 3U :
                         channel->power >= CONFIG_TX_POWER_MID ? 2U : 1U;

    if (channel->mode == OPMODE_FM) {
        uint16_t tone = TONE_NONE;
        if (channel->fm.rxToneEn != 0U) {
            if (!_encodeTone(channel->fm.rxToneType, channel->fm.rxTone,
                             &tone))
                return -EINVAL;
        }
        channelData->ctcss_dcs_receive = tone;

        tone = TONE_NONE;
        if (channel->fm.txToneEn != 0U) {
            if (!_encodeTone(channel->fm.txToneType, channel->fm.txTone,
                             &tone))
                return -EINVAL;
        }
        channelData->ctcss_dcs_transmit = tone;
    } else {
        if ((channel->dmr.dmr_timeslot < 1U) ||
            (channel->dmr.dmr_timeslot > 2U) ||
            (channel->dmr.rxColorCode > 15U) ||
            (channel->dmr.txColorCode > 15U))
            return -EINVAL;

        channelData->contact_name_index = channel->dmr.contact_index;
        channelData->repeater_slot = channel->dmr.dmr_timeslot;
        channelData->colorcode = channel->dmr.txColorCode;
    }

    return 0;
}

/*
 * Write len bytes, at most a sector, at address of the external flash. Each
 * sector the bytes touch is read, changed, erased and written back, since a
 * record may cross a sector boundary; then the bytes are read back.
 */
static int _writeFlash(const uint32_t address, const void *data,
                       const size_t len)
{
    const size_t eraseSize = eflash.info->erase_size;
    if ((eraseSize == 0U) || (len > eraseSize) || (address + len < address))
        return -EINVAL;

    uint8_t *sector = (uint8_t *)malloc(eraseSize);
    if (sector == NULL)
        return -ENOMEM;

    const uint8_t *src = (const uint8_t *)data;
    uint32_t addr = address;
    size_t left = len;
    int ret = 0;

    while (left > 0U) {
        const uint32_t sectorAddress = addr - (addr % eraseSize);
        const size_t offset = addr - sectorAddress;
        size_t chunk = eraseSize - offset;
        if (chunk > left)
            chunk = left;

        ret = nvm_devRead(&eflash, sectorAddress, sector, eraseSize);
        if (ret < 0)
            goto exit;

        if (memcmp(sector + offset, src, chunk) != 0) {
            memcpy(sector + offset, src, chunk);
            ret = nvm_devErase(&eflash, sectorAddress, eraseSize);
            if (ret < 0)
                goto exit;
            ret = nvm_devWrite(&eflash, sectorAddress, sector, eraseSize);
            if (ret < 0)
                goto exit;
        }

        addr += chunk;
        src += chunk;
        left -= chunk;
    }

    ret = nvm_devRead(&eflash, address, sector, len);
    if ((ret == 0) && (memcmp(sector, data, len) != 0))
        ret = -EIO;

exit:
    free(sector);
    return ret;
}

/*
 * A TYT name, UTF-16 in units, from an ASCII name: one character per
 * unit, zero filled, cut at units characters.
 */
static void _encodeName(const char *name, uint16_t *out, const size_t units)
{
    size_t i = 0;

    for (; (i < units) && (name[i] != '\0'); i++)
        out[i] = (uint8_t)name[i];
    for (; i < units; i++)
        out[i] = 0U;
}

/*
 * A TYT name slot holds a record: not zero, not erased.
 */
static bool _nameUsed(const uint16_t first)
{
    return (first != 0U) && (first != 0xFFFFU);
}

/*
 * Record for a channel written to an empty slot: the first used channel's,
 * so the vendor fields the encoder leaves alone keep values the radio uses,
 * or zeros on a codeplug without channels.
 */
static void _channelTemplate(mduv3x0Channel_t *channelData)
{
    for (uint32_t pos = 0; pos < maxNumChannels; pos++) {
        W25Qx_readData(chDataBaseAddr + pos * sizeof(mduv3x0Channel_t),
                       channelData, sizeof(*channelData));
        if (_nameUsed(channelData->name[0]))
            return;
    }

    memset(channelData, 0, sizeof(*channelData));
}

#ifdef CONFIG_FLASH_FS
/*
 * A write to the codeplug on a mounted volume without a codeplug file
 * creates an empty one, which the write then grows.
 */
static void _createFile(void)
{
    if ((source == CPS_SOURCE_NONE) && (cpsFs_create() == 0))
        source = CPS_SOURCE_FILE;
}
#endif

int cps_writeChannel(const channel_t channel, const uint16_t pos)
{
#ifdef CONFIG_FLASH_FS
    _createFile();
    if (source == CPS_SOURCE_FILE)
        return cpsFs_writeChannel(&channel, pos);
    if ((source == CPS_SOURCE_NONE) || fs_isMounted())
        return -EBUSY;
#endif
    if (pos >= maxNumChannels)
        return -EINVAL;

    const uint32_t address = chDataBaseAddr +
                             (uint32_t)pos * sizeof(mduv3x0Channel_t);
    mduv3x0Channel_t channelData;
    int ret = nvm_devRead(&eflash, address, &channelData, sizeof(channelData));
    if (ret < 0)
        return ret;
    // An empty slot takes a used channel's record for the bits not encoded
    if (!_nameUsed(channelData.name[0])) {
        if (channel.name[0] == '\0')
            return -ENOENT;
        _channelTemplate(&channelData);
    }

    // An empty name empties the slot
    if (channel.name[0] == '\0') {
        memset(channelData.name, 0, sizeof(channelData.name));
    } else {
        ret = _encodeChannel(&channel, &channelData);
        if (ret < 0)
            return ret;
    }

    return _writeFlash(address, &channelData, sizeof(channelData));
}

int cps_writeContact(const contact_t contact, const uint16_t pos)
{
#ifdef CONFIG_FLASH_FS
    _createFile();
    if (source == CPS_SOURCE_FILE)
        return cpsFs_writeContact(&contact, pos);
    if ((source == CPS_SOURCE_NONE) || fs_isMounted())
        return -EBUSY;
#endif
    if (pos >= maxNumContacts)
        return -EINVAL;

    const uint32_t address = contactBaseAddr +
                             (uint32_t)pos * sizeof(mduv3x0Contact_t);
    mduv3x0Contact_t contactData;
    int ret = nvm_devRead(&eflash, address, &contactData, sizeof(contactData));
    if (ret < 0)
        return ret;

    // An empty name empties the slot
    if (contact.name[0] == '\0') {
        if (!_nameUsed(contactData.name[0]))
            return -ENOENT;
        memset(contactData.name, 0, sizeof(contactData.name));
        return _writeFlash(address, &contactData, sizeof(contactData));
    }

    if (contact.mode != OPMODE_DMR)
        return -ENOTSUP;
    if ((contact.info.dmr.id == 0U) ||
        (contact.info.dmr.id > 0xFFFFFFU))
        return -EINVAL;

    // The inverse of cps_readContact()
    contactData.id[0] = contact.info.dmr.id & 0xFFU;
    contactData.id[1] = (contact.info.dmr.id >> 8) & 0xFFU;
    contactData.id[2] = (contact.info.dmr.id >> 16) & 0xFFU;
    contactData.type = contact.info.dmr.contactType;
    contactData.receive_tone = contact.info.dmr.rx_tone ? 1U : 0U;
    const uint8_t slot = cps_contactSlot(&contact);
    contactData.timeslot = (slot != 0U) ? slot : CONTACT_SLOT_CHANNEL;
    _encodeName(contact.name, contactData.name,
                ARRAY_SIZE(contactData.name));

    return _writeFlash(address, &contactData, sizeof(contactData));
}

static int __attribute__((noinline))
    _writeNativeBank(const bankHdr_t *header, const uint32_t *channels,
                     const uint16_t pos)
{
    mduv3x0Zone_t zoneData;
    mduv3x0ZoneExt_t zoneExtData;
    const size_t members = ARRAY_SIZE(zoneData.member_a)
                         + ARRAY_SIZE(zoneExtData.ext_a);

    if (pos >= maxNumZones)
        return -ENOENT;
    if (header->ch_count > members)
        return -EINVAL;

    const uint32_t zoneAddr = zoneBaseAddr + pos * sizeof(mduv3x0Zone_t);
    const uint32_t zoneExtAddr = zoneExtBaseAddr
                               + pos * sizeof(mduv3x0ZoneExt_t);
    int ret = nvm_devRead(&eflash, zoneAddr, &zoneData, sizeof(zoneData));
    if (ret == 0)
        ret = nvm_devRead(&eflash, zoneExtAddr, &zoneExtData,
                          sizeof(zoneExtData));
    if (ret < 0)
        return ret;

    // An empty name empties the slot: no name, no members
    const bool used = header->name[0] != '\0';
    if (used)
        _encodeName(header->name, zoneData.name, ARRAY_SIZE(zoneData.name));
    else
        memset(zoneData.name, 0, sizeof(zoneData.name));

    // Members are 1-based, 0 ends the list; side B is left as it is
    for (size_t i = 0; i < members; i++) {
        uint16_t member = 0U;
        if (used && (i < header->ch_count)) {
            if (channels[i] >= maxNumChannels)
                return -EINVAL;
            member = (uint16_t)(channels[i] + 1U);
        }

        if (i < ARRAY_SIZE(zoneData.member_a))
            zoneData.member_a[i] = member;
        else
            zoneExtData.ext_a[i - ARRAY_SIZE(zoneData.member_a)] = member;
    }

    ret = _writeFlash(zoneAddr, &zoneData, sizeof(zoneData));
    if (ret == 0)
        ret = _writeFlash(zoneExtAddr, &zoneExtData, sizeof(zoneExtData));

    return ret;
}

int cps_writeBank(const bankHdr_t *header, const uint32_t *channels,
                  const uint16_t pos)
{
#ifdef CONFIG_FLASH_FS
    _createFile();
    if (source == CPS_SOURCE_FILE)
        return cpsFs_writeBank(header, channels, pos);
    if ((source == CPS_SOURCE_NONE) || fs_isMounted())
        return -EBUSY;
#endif
    return _writeNativeBank(header, channels, pos);
}

int cps_beginBatch(const enum cpsTable table)
{
#ifdef CONFIG_FLASH_FS
    _createFile();
    if (source == CPS_SOURCE_FILE)
        return cpsFs_beginBatch(table);
#else
    (void) table;
#endif
    return 0;
}

int cps_endBatch(void)
{
#ifdef CONFIG_FLASH_FS
    if (source == CPS_SOURCE_FILE)
        return cpsFs_endBatch();
#endif
    return 0;
}

int cps_slots(struct cpsSlots *slots)
{
#ifdef CONFIG_FLASH_FS
    if (source == CPS_SOURCE_FILE)
        return cpsFs_slots(slots);
    if (source == CPS_SOURCE_NONE) {
        memset(slots, 0, sizeof(*slots));
        return 0;
    }
#endif
    slots->contacts = maxNumContacts;
    slots->channels = maxNumChannels;
    slots->banks = maxNumZones;
    return 0;
}

int cps_findChannel(const char *name)
{
#ifdef CONFIG_FLASH_FS
    if (source == CPS_SOURCE_FILE)
        return cpsFs_findChannel(name);
#endif
    struct cpsSlots slots;
    channel_t channel;

    const int ret = cps_slots(&slots);
    if (ret < 0)
        return ret;

    for (uint16_t i = 0; i < slots.channels; i++) {
        // An empty slot is an error, or has no name
        if ((cps_readChannel(&channel, i) == 0) && (channel.name[0] != '\0')
            && (strncasecmp(channel.name, name, CPS_STR_SIZE) == 0))
            return i;
    }

    return -ENOENT;
}

int cps_find(const enum cpsTable table, const struct cpsMatch *match,
             uint16_t *pos, const uint16_t count)
{
#ifdef CONFIG_FLASH_FS
    if (source == CPS_SOURCE_FILE)
        return cpsFs_find(table, match, pos, count);
#endif
    struct cpsSlots slots;

    const int ret = cps_slots(&slots);
    if (ret < 0)
        return ret;

    return cps_findSlots(table, match, pos, count, &slots);
}

/*
 * The zone readers of the stock layout keep their frames of about 300 bytes
 * out of the path to the codeplug file, which goes deep into littlefs.
 */
static int __attribute__((noinline))
    _readNativeBankHeader(bankHdr_t *b_header, uint16_t pos)
{
    if(pos >= maxNumZones) return -1;

    mduv3x0Zone_t zoneData;
    mduv3x0ZoneExt_t zoneExtData;
    // Note: pos is 1-based to be consistent with channels
    uint32_t zoneAddr = zoneBaseAddr + pos * sizeof(mduv3x0Zone_t);
    uint32_t zoneExtAddr = zoneExtBaseAddr + pos * sizeof(mduv3x0ZoneExt_t);
    W25Qx_readData(zoneAddr, ((uint8_t *) &zoneData), sizeof(mduv3x0Zone_t));
    W25Qx_readData(zoneExtAddr, ((uint8_t *) &zoneExtData), sizeof(mduv3x0ZoneExt_t));

    // Check if zone is empty
    #pragma GCC diagnostic ignored "-Waddress-of-packed-member"
    if(wcslen((wchar_t *) zoneData.name) == 0) return -1;
    /*
     * Brutally convert channel name from unicode to char by truncating the most
     * significant byte
     */
    for(uint16_t i = 0; i < 16; i++)
    {
        b_header->name[i] = ((char) (zoneData.name[i] & 0x00FF));
    }
    b_header->ch_count = 64;
    return 0;
}

int cps_readBankHeader(bankHdr_t *b_header, uint16_t pos)
{
#ifdef CONFIG_FLASH_FS
    if (source == CPS_SOURCE_FILE)
        return cpsFs_readBankHeader(b_header, pos);
    if (source == CPS_SOURCE_NONE)
        return -ENOENT;
#endif
    return _readNativeBankHeader(b_header, pos);
}

static int __attribute__((noinline))
    _readNativeBankData(uint16_t bank_pos, uint16_t ch_pos)
{
    if(bank_pos >= maxNumZones) return -1;

    mduv3x0Zone_t zoneData;
    mduv3x0ZoneExt_t zoneExtData;
    uint32_t zoneAddr = zoneBaseAddr + bank_pos * sizeof(mduv3x0Zone_t);
    uint32_t zoneExtAddr = zoneExtBaseAddr + bank_pos * sizeof(mduv3x0ZoneExt_t);
    W25Qx_readData(zoneAddr, ((uint8_t *) &zoneData), sizeof(mduv3x0Zone_t));
    W25Qx_readData(zoneExtAddr, ((uint8_t *) &zoneExtData), sizeof(mduv3x0ZoneExt_t));

    // Check if zone is empty
    #pragma GCC diagnostic ignored "-Waddress-of-packed-member"
    if(wcslen((wchar_t *) zoneData.name) == 0) return -1;
    // Channel index in zones are 1 based because an empty zone contains 0s
    // OpenRTX CPS interface is 0-based so we decrease by one
    if (ch_pos < 16)
        return zoneData.member_a[ch_pos] - 1;
    else
        return zoneExtData.ext_a[ch_pos - 16] - 1;
}

int cps_readBankData(uint16_t bank_pos, uint16_t ch_pos)
{
#ifdef CONFIG_FLASH_FS
    if (source == CPS_SOURCE_FILE)
        return cpsFs_readBankData(bank_pos, ch_pos);
    if (source == CPS_SOURCE_NONE)
        return -ENOENT;
#endif
    return _readNativeBankData(bank_pos, ch_pos);
}

int cps_readContact(contact_t *contact, uint16_t pos)
{
#ifdef CONFIG_FLASH_FS
    if (source == CPS_SOURCE_FILE)
        return cpsFs_readContact(contact, pos);
    if (source == CPS_SOURCE_NONE)
        return -ENOENT;
#endif
    if(pos >= maxNumContacts) return -1;

    mduv3x0Contact_t contactData;
    // Note: pos is 1-based to be consistent with channels
    uint32_t contactAddr = contactBaseAddr + pos * sizeof(mduv3x0Contact_t);
    W25Qx_readData(contactAddr, ((uint8_t *) &contactData), sizeof(mduv3x0Contact_t));

    // Check if contact is empty
    if(wcslen((wchar_t *) contactData.name) == 0) return -1;

    memset(contact, 0, sizeof(*contact));
    /*
     * Brutally convert channel name from unicode to char by truncating the most
     * significant byte
     */
    for(uint16_t i = 0; i < 16; i++)
    {
        contact->name[i] = ((char) (contactData.name[i] & 0x00FF));
    }

    contact->mode = OPMODE_DMR;

    // Copy contact DMR ID
    contact->info.dmr.id = contactData.id[0]
                         | (contactData.id[1] << 8)
                         | (contactData.id[2] << 16);

    // Copy contact details
    contact->info.dmr.contactType = contactData.type;
    contact->info.dmr.rx_tone     = contactData.receive_tone ? true : false;
    if (contactData.timeslot != CONTACT_SLOT_CHANNEL)
        cps_setContactSlot(contact, contactData.timeslot);

    return 0;
}

int cps_writeRxGroup(uint16_t pos, const uint32_t *ids, size_t count)
{
#ifdef CONFIG_FLASH_FS
    _createFile();
    if (source == CPS_SOURCE_FILE)
        return cpsFs_writeRxGroup(pos, ids, count);
#else
    (void) pos;
    (void) ids;
    (void) count;
#endif
    // The TYT lists hold contact numbers, not IDs
    return -ENOTSUP;
}

int cps_readRxGroup(uint16_t pos, uint32_t *ids, size_t maxIds)
{
#ifdef CONFIG_FLASH_FS
    if (source == CPS_SOURCE_FILE)
        return cpsFs_readRxGroup(pos, ids, maxIds);
    if (source == CPS_SOURCE_NONE)
        return -ENOENT;
#endif
    mduv3x0GroupList_t list;
    size_t count = 0;

    // Group list index in a channel is 1-based, 0 means no list
    if((pos == 0) || (pos > maxNumGroupLists))
        return -ENOENT;

    uint32_t addr = groupListBaseAddr + (pos - 1) * sizeof(mduv3x0GroupList_t);
    W25Qx_readData(addr, ((uint8_t *) &list), sizeof(list));

    for(size_t i = 0; i < ARRAY_SIZE(list.member); i++)
    {
        contact_t contact;

        if((list.member[i] == 0) || (list.member[i] == 0xFFFF))
            break;

        if(count >= maxIds)
            break;

        if(cps_readContact(&contact, list.member[i]) == 0)
            ids[count++] = contact.info.dmr.id;
    }

    return (int) count;
}
