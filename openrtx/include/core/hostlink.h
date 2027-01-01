/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HOSTLINK_H
#define HOSTLINK_H

#include "protocols/data/dmr_data.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Host link: control of the radio and data exchange with a PC over the USB
 * serial port, see scripts/rtxctl.py.
 *
 * Frames are SLIP encoded (core/slip.h). A frame is
 *
 *     | type (1) | sequence (1) | payload | CRC-16 (2) |
 *
 * the CRC being crc_ccitt() of type, sequence and payload, most significant
 * byte first. Multi-byte payload fields are little endian.
 *
 * The PC sends commands; the radio answers each one with a response, of type
 * command | HOSTLINK_RESPONSE, the same sequence number, and a payload that
 * starts with a status byte: 0, or minus an enum hostlinkStatus value. The
 * PC sends the
 * next command only once it has the response: the radio buffers one frame.
 * Frames failing the CRC get no response.
 *
 * The radio sends events, unprompted and with sequence number 0, once the PC
 * has enabled them with HOSTLINK_CMD_SET_EVENTS. The PC clears them before
 * closing the port: the radio also clears them when writes fail.
 */

#define HOSTLINK_VERSION 1         ///< Protocol version, in the ping response.
#define HOSTLINK_FRAME_MAX 512     ///< Largest frame from the PC, decoded.
#define HOSTLINK_RESPONSE 0x80     ///< Set in the type of responses.
#define HOSTLINK_AUDIO_SAMPLES 160 ///< Samples of an audio frame, 20 ms.
#define HOSTLINK_PTT_HOLD_MS 2000  ///< PC PTT without news before release.
#define HOSTLINK_NVM_READ_MAX 512  ///< Bytes of HOSTLINK_CMD_NVM_READ.
#define HOSTLINK_NVM_WRITE_MAX 256 ///< Bytes of HOSTLINK_CMD_NVM_WRITE.
#define HOSTLINK_FS_READ_MAX 512   ///< Bytes of HOSTLINK_CMD_FS_READ.
#define HOSTLINK_FS_WRITE_MAX 256  ///< Bytes of HOSTLINK_CMD_FS_WRITE.
#define HOSTLINK_FS_IDLE_MS 500    ///< A file being written stays open.
#define HOSTLINK_FS_FORMAT_WORD "FORMAT" ///< Confirms HOSTLINK_CMD_FS_FORMAT.
#define HOSTLINK_CPS_READ_MAX 512        ///< Bytes of HOSTLINK_CMD_CPS_READ.
#define HOSTLINK_CPS_ZONE_MAX 64         ///< Channels of a zone in CPS_READ.
#define HOSTLINK_CPS_RXGROUP_MAX 32      ///< IDs of an RX group in CPS_READ.

/**
 * Bursts of HOSTLINK_CMD_SEND_DMR_BURSTS: as many as the packet buffer of
 * the DMR transmission holds.
 */
#define HOSTLINK_MAX_BURSTS (DMR_DATA_MTU / DMR_DATA_BLOCK_BYTES)

/**
 * Errors, in response and HOSTLINK_EVT_DMR_TX_DONE status bytes, negated:
 * the Linux errno numbers, the same whatever the radio's C library numbers
 * them.
 */
enum hostlinkStatus {
    HOSTLINK_OK = 0,
    HOSTLINK_EPERM = 1,          ///< Not in the right mode.
    HOSTLINK_ENOENT = 2,         ///< No such NVM area or file.
    HOSTLINK_EIO = 5,            ///< Any other error.
    HOSTLINK_EBADF = 9,          ///< File not open for that.
    HOSTLINK_EAGAIN = 11,        ///< Try again.
    HOSTLINK_ENOMEM = 12,        ///< Out of memory.
    HOSTLINK_EACCES = 13,        ///< Refused by the other radio.
    HOSTLINK_EBUSY = 16,         ///< Queue full, send again later.
    HOSTLINK_EEXIST = 17,        ///< The file exists.
    HOSTLINK_ENODEV = 19,        ///< No file system mounted.
    HOSTLINK_ENOTDIR = 20,       ///< Not a directory.
    HOSTLINK_EISDIR = 21,        ///< Is a directory.
    HOSTLINK_EINVAL = 22,        ///< Bad payload.
    HOSTLINK_EFBIG = 27,         ///< File too large.
    HOSTLINK_ENOSPC = 28,        ///< File system full.
    HOSTLINK_ERANGE = 34,        ///< Frequency out of the radio's bands.
    HOSTLINK_ENAMETOOLONG = 36,  ///< File name too long.
    HOSTLINK_ENOTEMPTY = 39,     ///< Directory not empty.
    HOSTLINK_EBADMSG = 74,       ///< Broken data.
    HOSTLINK_EDESTADDRREQ = 89,  ///< No DNS server set.
    HOSTLINK_EMSGSIZE = 90,      ///< Text or file too long.
    HOSTLINK_ENOTSUP = 95,       ///< Unknown command, or not on this radio.
    HOSTLINK_EADDRNOTAVAIL = 99, ///< No DMR ID set.
    HOSTLINK_ENETDOWN = 100,     ///< No network.
    HOSTLINK_ECONNRESET = 104,   ///< The other end broke the connection off.
    HOSTLINK_ENOTCONN = 107,     ///< No connection open.
    HOSTLINK_ETIMEDOUT = 110,    ///< The repeater or radio did not answer.
    HOSTLINK_ECONNREFUSED = 111, ///< The other end refused the connection.
    HOSTLINK_EHOSTUNREACH = 113, ///< No way to that address.
    HOSTLINK_ECANCELED = 125,    ///< The mode was left before sending.
};

/**
 * Kinds of the target of HOSTLINK_CMD_SET_DMR.
 */
enum hostlinkDmrTarget {
    HOSTLINK_DMR_TARGET_CONTACT = 0, ///< The channel's contact, the ID is 0.
    HOSTLINK_DMR_TARGET_GROUP,       ///< A talkgroup.
    HOSTLINK_DMR_TARGET_PRIVATE,     ///< A station.
};

/**
 * Commands, from the PC. Payloads, then response payloads after the status.
 */
enum hostlinkCmd {
    /// -, then version (1), largest command payload (2), radio name (10).
    HOSTLINK_CMD_PING = 0x01,
    /// -, then mode (1), RX/TX (1), RX and TX frequency in Hz (4 + 4),
    /// RSSI in dBm (2, signed), power in mW (4), bandwidth (1), DMR own ID
    /// (4), colour code (1), timeslot (1), destination (4), call active (1),
    /// caller (4), events enabled (1), RSSI before the band offset in dBm
    /// (2, signed), squelch in dBm (1, signed), RSSI offset VHF and UHF in
    /// dB (1 + 1, signed), offset of the converter in 100 Hz (4, signed, 0
    /// without one, core/converter.h): the radio shows the tuned frequency,
    /// which is the one of all commands, and this offset.
    HOSTLINK_CMD_STATUS = 0x02,
    /// RX frequency, TX frequency in Hz (4 + 4); TX 0 is the RX frequency.
    HOSTLINK_CMD_SET_FREQ = 0x03,
    /// Operating mode (1), enum opmode.
    HOSTLINK_CMD_SET_MODE = 0x04,
    /// Colour code (1), timeslot (1): the channel must be in DMR or DMR2. Or
    /// kind (1), ID (4): whom PTT calls on this channel, enum
    /// hostlinkDmrTarget.
    HOSTLINK_CMD_SET_DMR = 0x05,
    /// TX power in mW (4).
    HOSTLINK_CMD_SET_POWER = 0x06,
    /// Events to send (1), enum hostlinkEventMask. -ENOMEM: no memory for
    /// their queues, the events stay as they were.
    HOSTLINK_CMD_SET_EVENTS = 0x07,
    /// -, then heap size (4), free heap (4), lowest free heap since boot
    /// (4), in bytes; all 0 where the platform does not count them.
    HOSTLINK_CMD_MEMORY = 0x08,
    /// -: answered, then the radio restarts into the bootloader's firmware
    /// update mode, where it stays until a firmware is written. -ENOTSUP on
    /// radios without it, -EBUSY while transmitting.
    HOSTLINK_CMD_BOOTLOADER = 0x09,
    /// -, then text: the cause of the last reset and the error that caused
    /// it, if one was recorded. -ENOTSUP on radios without it.
    HOSTLINK_CMD_CRASH_REPORT = 0x0A,
    /// -, then per started thread: name (8, null padded), stack size u32,
    /// lowest free stack since the thread started u32. Empty where stacks
    /// are not profiled.
    HOSTLINK_CMD_STACKS = 0x0B,
    /// RSSI offset VHF, UHF in dB (1 + 1, signed, within +-50): stored in
    /// the settings, added to the reading on that band. -ERANGE beyond,
    /// -ENOTSUP on radios without CONFIG_RSSI_CAL.
    HOSTLINK_CMD_SET_RSSI_CAL = 0x0C,
    /// Squelch in dBm (1, signed, -127 to -61): stored in the settings.
    /// -ERANGE outside, -ENOTSUP on radios without CONFIG_RSSI_CAL.
    HOSTLINK_CMD_SET_SQUELCH = 0x0D,
    /// Transport (1), enum sms_transport, destination (4), text: DMR, in
    /// the format of the transport (TMS, DMR Standard, ETSI, Hytera,
    /// Defined), on the current DMR or DMR2 channel; CW, Hellschreiber or DTMF digits
    /// (destination ignored) in the CW mode, then back to the mode in use;
    /// M17 (destination ignored, text: callsign, null byte, message) in the
    /// M17 mode, then back; mesh in the M17 mode, then back, the destination
    /// a station ID or 16777215 for everybody; 0: the text starts with a
    /// callsign and a null byte, whose DMR ID the radio looks up: -ENOENT
    /// for an unknown one, -EEXIST for one with several IDs.
    HOSTLINK_CMD_SEND_SMS = 0x10,
    /// Destination (4), SAP (1), flags (1, enum hostlinkDataFlag), packet:
    /// sent as a DMR data packet. Completion in HOSTLINK_EVT_DMR_TX_DONE, for
    /// a confirmed one when the other radio answered, or never did.
    HOSTLINK_CMD_SEND_DMR_DATA = 0x11,
    /// Burst payloads, 12 bytes each: a data header, then rate 1/2 blocks,
    /// sent as they are. Completion in HOSTLINK_EVT_DMR_TX_DONE.
    HOSTLINK_CMD_SEND_DMR_BURSTS = 0x12,
    /// Keys (4), enum key, flags (1, bit 0: long press): a key press, as
    /// from the keypad.
    HOSTLINK_CMD_KEY = 0x20,
    /// -: the next HOSTLINK_EVT_SCREEN events carry the whole screen.
    HOSTLINK_CMD_SCREEN = 0x21,
    /// On (1): DMR and DMR2 transmit, with the PC's audio; FM transmits as
    /// with the PTT held. Released after HOSTLINK_PTT_HOLD_MS without
    /// HOSTLINK_CMD_PTT or audio.
    HOSTLINK_CMD_PTT = 0x22,
    /// HOSTLINK_AUDIO_SAMPLES samples, 16 bit signed, 8 kHz: transmitted in
    /// place of the microphone while the PC holds the PTT. -EBUSY when the
    /// queue is full: send it again. -ENOMEM: no memory for the queue.
    HOSTLINK_CMD_AUDIO = 0x23,
    /// Area (1), an index of the radio's NVM table, then size (4), erase
    /// unit (4), flags (1), enum hostlinkNvmFlag, name. -ENOENT past the
    /// last area.
    HOSTLINK_CMD_NVM_INFO = 0x30,
    /// Area (1), offset (4), length (2, up to HOSTLINK_NVM_READ_MAX), then
    /// the bytes.
    HOSTLINK_CMD_NVM_READ = 0x31,
    /// Area (1), offset (4): erase the erase unit there. -ENOTSUP in an
    /// area without HOSTLINK_NVM_ERASE, -EBUSY while transmitting.
    HOSTLINK_CMD_NVM_ERASE = 0x32,
    /// Area (1), offset (4), bytes (up to HOSTLINK_NVM_WRITE_MAX): write
    /// them; an area with HOSTLINK_NVM_ERASE is erased first, by the PC.
    /// -ENOTSUP in an area without HOSTLINK_NVM_WRITE, -EBUSY while
    /// transmitting.
    HOSTLINK_CMD_NVM_WRITE = 0x33,
    /// Operation (1), enum hostlinkScanOp, then its payload: the channel
    /// scan, core/hostlink_scan.h. -ENOTSUP without CONFIG_SCAN.
    HOSTLINK_CMD_SCAN = 0x60,
    /// Operation (1), enum hostlinkDualOp, then its payload: A/B sides and
    /// dual watch. -ENOTSUP on radios without CONFIG_DUAL_WATCH.
    HOSTLINK_CMD_DUAL_WATCH = 0x61,
    /// op u8 (core/hostlink_scope.h), then by operation. Band scope.
    HOSTLINK_CMD_SCOPE = 0x62,
    /// op u8 (core/hostlink_foxhunt.h), then by operation. Fox hunt.
    HOSTLINK_CMD_FOX_HUNT = 0x63,
    /// Op (1), enum hostlinkSstvOp, then its arguments: SSTV receive, see
    /// the operations. -ENOTSUP without SSTV receive.
    HOSTLINK_CMD_SSTV = 0x64,
    /// Operation (1), enum hostlinkC6000Op, then its payload: M17 and System
    /// Fusion through the HR_C6000's own modem, and the deviation settings.
    /// -ENOTSUP for an operation the radio does not have.
    HOSTLINK_CMD_C6000 = 0x65,
    /// Operation (1), enum hostlinkLogOp in core/hostlink_log.h: the event
    /// log and the Last Heard list.
    HOSTLINK_CMD_LOG = 0x66,
    /// Operation (1), enum hostlinkShiftOp in core/hostlink_shift.h: the
    /// repeater shift and the TX status.
    HOSTLINK_CMD_SHIFT = 0x67,
    /// Operation (1), enum hostlinkM17Op in core/hostlink_m17.h: BERT,
    /// reflector commands, destination and the M17 extras' settings.
    HOSTLINK_CMD_M17 = 0x68,
    /// Operation (1), enum hostlinkConfigOp in core/hostlink_config.h: read
    /// the text configuration files again. -ENOTSUP without them.
    HOSTLINK_CMD_CONFIG = 0x69,
    /// Operation (1), enum hostlinkRecorderOp in core/hostlink_recorder.h:
    /// the voice recorder. -ENOTSUP without it.
    HOSTLINK_CMD_RECORDER = 0x6A,
    /// Index of the first event (1). The trace kept across a reset
    /// (core/trace.h) from that event, text; an empty reply after the last.
    HOSTLINK_CMD_TRACE = 0x6B,
    /// Operation (1), enum hostlinkKissOp in core/hostlink_kiss.h: AX.25
    /// frames for a KISS TNC on the PC. SEND needs the setting kiss_tx.
    HOSTLINK_CMD_KISS = 0x6C,
    /// Operation (1), enum hostlinkXferOp in core/hostlink_xfer.h: file
    /// transfer to another radio and zone share. -ENOTSUP without them.
    HOSTLINK_CMD_XFER = 0x6D,
    /// Operation (1), enum hostlinkScriptOp in core/hostlink_script.h: the
    /// scripts on the radio. -ENOTSUP without them.
    HOSTLINK_CMD_SCRIPT = 0x6E,
    /// Index (2), from 0: tune that channel of the memory, or of the bank in
    /// use. -EPERM off the memory screen or while scanning, -ENOENT for a
    /// channel that is not there.
    HOSTLINK_CMD_CHANNEL = 0x6F,
    /// Index (1), 0 the last heard: a weather balloon heard in the mode
    /// SONDE (core/hostlink_sonde.h). -EPERM outside it, -ENOENT past the
    /// last.
    HOSTLINK_CMD_SONDE = 0x70,
    /// Operation (1), enum hostlinkOokOp in core/hostlink_ook.h: what the
    /// mode OOK hears. -EPERM outside it.
    HOSTLINK_CMD_OOK_RX = 0x72,
    /// Flags (1), enum hostlinkSaveFlag, then a name of 0 to 16 characters,
    /// none for a proposed one: stores what is tuned now as a new channel.
    /// Answers with its position (2), from 0, and 1 if it is in the zone (1).
    /// -EINVAL for a bad name, -ENOENT without a zone in use.
    HOSTLINK_CMD_SAVE_CHANNEL = 0x73,
    /// Operation (1), enum hostlinkHotspotOp in core/hotspot.h: the radio as
    /// the modem of a hotspot program. -ENOTSUP without it.
    HOSTLINK_CMD_HOTSPOT = 0x74,

    /*
     * File system commands (core/hostlink_fs.h), 0x50 to 0x5F: the range of
     * the module. Paths are absolute, without a NUL, last in the payload
     * unless said otherwise. All answer -ENODEV while no volume is mounted;
     * those that change the volume answer -EBUSY while transmitting.
     */

    /// -, then block size (4), block count (4), blocks in use (4).
    HOSTLINK_CMD_FS_INFO = 0x50,
    /// First entry (2), path of a directory, then its entries from that one,
    /// as many as fit: type (1), enum fsType, size (4), name length (1),
    /// name. None past the last.
    HOSTLINK_CMD_FS_LIST = 0x51,
    /// Path, then type (1), enum fsType, size (4).
    HOSTLINK_CMD_FS_STAT = 0x52,
    /// Offset (4), length (2, up to HOSTLINK_FS_READ_MAX), path, then the
    /// bytes: fewer at the end of the file.
    HOSTLINK_CMD_FS_READ = 0x53,
    /// Offset (4), path length (1), path, bytes (up to
    /// HOSTLINK_FS_WRITE_MAX). Offset 0 creates or truncates the file; any
    /// other offset must be the file's size, else -EINVAL. The first chunk
    /// is stored when answered. The next ones of HOSTLINK_FS_WRITE_MAX bytes
    /// are stored with a shorter one, which may be empty, with any other
    /// command, or after HOSTLINK_FS_IDLE_MS without a chunk; an error then
    /// is the answer to the next command on files.
    HOSTLINK_CMD_FS_WRITE = 0x54,
    /// Path: remove a file or an empty directory.
    HOSTLINK_CMD_FS_REMOVE = 0x55,
    /// Path: create a directory.
    HOSTLINK_CMD_FS_MKDIR = 0x56,
    /// Old path, NUL, new path: rename, replacing a file at the new path.
    HOSTLINK_CMD_FS_RENAME = 0x57,
    /// HOSTLINK_FS_FORMAT_WORD, without a NUL: erase the volume, write an
    /// empty one and mount it. -EINVAL without the word, -EBUSY with files
    /// open or while transmitting.
    HOSTLINK_CMD_FS_FORMAT = 0x58,
    /// Kind (1), enum hostlinkCpsKind, first index (2), then a count (1)
    /// and that many records from that index, as many as fit in
    /// HOSTLINK_CPS_READ_MAX: present (1), 0 for an unused slot, and the
    /// record, zeros when unused. Contact: contact_t; channel: channel_t;
    /// zone: bankHdr_t and HOSTLINK_CPS_ZONE_MAX channel indices (4 each,
    /// -1 past its count); RX group, from 1: an ID count (1) and
    /// HOSTLINK_CPS_RXGROUP_MAX IDs (4 each). The packed structs of
    /// core/cps.h, as the RTXC file stores them. Reads the radio's codeplug
    /// for the migration into files; -ENOTSUP for a kind the radio lacks.
    HOSTLINK_CMD_CPS_READ = 0x59,
    /// -: flush the log and unmount the volume, so that the PC may write
    /// the flash under it (an NVM restore); it is mounted again at the next
    /// boot. -EBUSY with files open.
    HOSTLINK_CMD_FS_UNMOUNT = 0x5A,
    /// Bandwidth (1), enum bandwidth: of the current channel or VFO.
    HOSTLINK_CMD_SET_BANDWIDTH = 0x5B,
    /// Operation (1), enum hostlinkNetOp of core/hostlink_net.h, and its
    /// payload: a connection of the radio to another station, by radio.
    HOSTLINK_CMD_NET = 0x5C,
};

/**
 * Flags of HOSTLINK_CMD_SAVE_CHANNEL.
 */
enum hostlinkSaveFlag {
    HOSTLINK_SAVE_ZONE = 0x01, ///< Also put it into the zone in use.
};

/**
 * Record kinds of HOSTLINK_CMD_CPS_READ.
 */
enum hostlinkCpsKind {
    HOSTLINK_CPS_CONTACT = 1, ///< contact_t, from 0.
    HOSTLINK_CPS_CHANNEL = 2, ///< channel_t, from 0.
    HOSTLINK_CPS_ZONE = 3,    ///< bankHdr_t and channel indices, from 0.
    HOSTLINK_CPS_RXGROUP = 4, ///< DMR RX group list, from 1.
};

/**
 * Operations of HOSTLINK_CMD_DUAL_WATCH. Times are in ms, multiples of
 * 100, quiet time and interval within 500 - 10000 (-ERANGE outside).
 */
enum hostlinkDualOp {
    /// -, then side shown (1, 0 A, 1 B), dual watch on (1), mode (1, enum
    /// dualMode), receiver on the other side (1), last change (1, enum
    /// dualEvent), changes counted (1), quiet time (2), interval (2), and
    /// the other side: memory channel (1), its index (2), RX and TX
    /// frequency in Hz (4 + 4), operating mode (1); then the channel of the
    /// list tuned or heard last (2, from 1, 0 none).
    HOSTLINK_DUAL_STATUS = 0,
    /// Side (1, 0 A, 1 B): shown once the UI is on a main screen.
    HOSTLINK_DUAL_SELECT = 1,
    /// On (1, 0 or 1): dual watch on or off.
    HOSTLINK_DUAL_ENABLE = 2,
    /// -, then on (1), mode (1), quiet time (2), interval (2), hold time
    /// (2, 500 - 10000), settling time (2, 30 - 500, multiple of 10), alert
    /// (1, enum dualAlert), PTT while holding (1, enum dualPtt).
    HOSTLINK_DUAL_GET = 3,
    /// The response of HOSTLINK_DUAL_GET, or its first 6 bytes: stored in
    /// the settings.
    HOSTLINK_DUAL_SET = 4,
};

/**
 * Operations of HOSTLINK_CMD_SSTV. The status is HOSTLINK_SSTV_STATUS_BYTES:
 * flags (1), enum hostlinkSstvFlag, VIS code (1), pictures started (2), rows
 * received of the last picture (2), its last row (2), mode (8, null padded).
 */
enum hostlinkSstvOp {
    /// -: the status.
    HOSTLINK_SSTV_STATUS = 0x00,
    /// Row (1), below CONFIG_SCREEN_HEIGHT: the status, then that row of the
    /// screen as CONFIG_SCREEN_WIDTH RGB565 pixels (2 each), read back from
    /// the framebuffer: the picture only while HOSTLINK_SSTV_SHOWN is set.
    HOSTLINK_SSTV_ROW = 0x01,
    /// -: speaker (1, 0 or 1), TX source (1, 0 test card, 1 screen), then
    /// with CONFIG_SSTV_SAVE picture saving (1, enum sstvSaveMode) and the
    /// pictures kept (1, index of sstvSave_keepCount()).
    HOSTLINK_SSTV_GET_SETTINGS = 0x02,
    /// Speaker (1), TX source (1), then optionally saving (1) and pictures
    /// kept (1), as HOSTLINK_SSTV_GET_SETTINGS.
    HOSTLINK_SSTV_SET_SETTINGS = 0x03,
    /// -: the picture saver: busy (1, a picture being written), pictures
    /// saved (2), discarded for too few rows (2), failed (2) and rows
    /// dropped (2) since boot. ENOTSUP without CONFIG_SSTV_SAVE.
    HOSTLINK_SSTV_SAVE_STATUS = 0x04,
    /// Path of a bitmap on the file system: send it, fitted into 160x128,
    /// as a Martin M1 picture; the UI then returns to the mode in use.
    /// ENOENT without the file. Needs CONFIG_SSTV only.
    HOSTLINK_SSTV_SEND = 0x05,
};

#define HOSTLINK_SSTV_SAVE_STATUS_BYTES 9 ///< Of HOSTLINK_SSTV_SAVE_STATUS.

#define HOSTLINK_SSTV_STATUS_BYTES 16     ///< Status of HOSTLINK_CMD_SSTV.

/**
 * Flags of the HOSTLINK_CMD_SSTV status.
 */
enum hostlinkSstvFlag {
    HOSTLINK_SSTV_SHOWN = 0x01,     ///< The last picture is on the screen.
    HOSTLINK_SSTV_RECEIVING = 0x02, ///< The last picture is still arriving.
    HOSTLINK_SSTV_SUPPORTED = 0x04, ///< The last VIS code is a known mode.
};

/**
 * Kinds of HOSTLINK_EVT_SSTV.
 */
enum hostlinkSstvEvent {
    HOSTLINK_SSTV_START = 0x00, ///< A picture starts.
    HOSTLINK_SSTV_END = 0x01,   ///< The picture ended or was cut off.
};

/**
 * Operations of HOSTLINK_CMD_C6000.
 */
enum hostlinkC6000Op {
    /// -, then HOSTLINK_C6000_STATUS_BYTES: modes (1, bit 0 M17, bit 1
    /// System Fusion through the modem), state (1, bit 0 symbol
    /// transmission, bit 1 PA allowed, bit 2 FM copy), symbol transmissions
    /// ended, data slots sent, idle slots for lack of data, transmissions
    /// ended by a missing timeslot interrupt, FM copy halves read, FM copy
    /// restarts after a stall (4 each, since boot).
    HOSTLINK_C6000_STATUS = 0x00,
    /// Mode (1), enum opmode, then the deviation setting (2) and its
    /// default (2), in Hz, and through the modem Mod1 (1) and Mod2 (1) at
    /// the current TX frequency and clipped (1), else zero. M17, System
    /// Fusion and DMR, -ENOTSUP for other modes.
    HOSTLINK_C6000_GET_DEVIATION = 0x01,
    /// Mode (1), deviation in Hz (2, 0 for the default): the setting of the
    /// menu, saved, applied at once on both paths. -ERANGE out of
    /// 1000 - 4000 Hz.
    HOSTLINK_C6000_SET_DEVIATION = 0x02,
    /// -, then HOSTLINK_C6000_OPTIONS_BYTES: path selectable (1, 0 where
    /// the modem is the only path), then the settings: through the modem
    /// (1), invert RX on VHF (1), on UHF (1), invert TX (1), RX gain (1,
    /// 1 - 7), idle symbols (1, enum chipIdle), dibits (1, enum
    /// chipDibits), interrupt timeout (1, enum chipTimeout).
    HOSTLINK_C6000_GET_OPTIONS = 0x03,
    /// The settings as HOSTLINK_C6000_GET_OPTIONS sends them, without the
    /// first byte: saved, applied at once outside TX. -EINVAL out of range.
    HOSTLINK_C6000_SET_OPTIONS = 0x04,
};

#define HOSTLINK_C6000_STATUS_BYTES 26 ///< Of HOSTLINK_C6000_STATUS.
#define HOSTLINK_C6000_OPTIONS_BYTES 9 ///< Of HOSTLINK_C6000_GET_OPTIONS.

/**
 * Flags of HOSTLINK_CMD_NVM_INFO.
 */
enum hostlinkNvmFlag {
    HOSTLINK_NVM_WRITE = 0x01, ///< The PC may write the area.
    HOSTLINK_NVM_ERASE = 0x02, ///< Erase before writing.
};

/**
 * Flags of a DMR data packet, sent or received.
 */
enum hostlinkDataFlag {
    HOSTLINK_DATA_GROUP = 0x01,     ///< The destination is a talkgroup.
    HOSTLINK_DATA_CONFIRMED = 0x02, ///< Confirmed data, answered.
    HOSTLINK_DATA_RATE_MASK = 0x0C, ///< Rate of the blocks: 0 is rate 1/2.
    HOSTLINK_DATA_RATE34 = 0x04,    ///< Rate 3/4.
    HOSTLINK_DATA_RATE1 = 0x08,     ///< Rate 1, without error correction.
};

/**
 * Events, from the radio.
 */
enum hostlinkEvent {
    /// Transport (1), source (4), destination (4), text: any messenger
    /// transport. HOSTLINK_EVENTS_MESSAGES.
    HOSTLINK_EVT_MESSAGE = 0x40,
    /// Source (4), destination (4), SAP (1), flags (1, enum
    /// hostlinkDataFlag), packet: a DMR data packet received.
    /// HOSTLINK_EVENTS_DMR_DATA.
    HOSTLINK_EVT_DMR_DATA = 0x41,
    /// Status (1): the data or bursts of the PC were sent (0), or not.
    HOSTLINK_EVT_DMR_TX_DONE = 0x42,
    /// Direction (1), kind (1), source (4), destination (4), FID (1), info
    /// (1), payload: a frame crossing the DMR chip. HOSTLINK_EVENTS_SPY.
    HOSTLINK_EVT_SPY = 0x43,
    /// Format (1), enum hostlinkScreenFormat, width (2), height (2), first
    /// row (2), rows (1), pixels: rows of the screen that changed.
    /// HOSTLINK_EVENTS_SCREEN.
    HOSTLINK_EVT_SCREEN = 0x44,
    /// HOSTLINK_AUDIO_SAMPLES samples, 16 bit signed, 8 kHz: received audio
    /// of the digital voice modes. HOSTLINK_EVENTS_AUDIO.
    HOSTLINK_EVT_AUDIO = 0x45,
    /// The scan status of HOSTLINK_SCAN_STATUS, when the scan stops on a
    /// signal, resumes or ends. HOSTLINK_EVENTS_SCAN.
    HOSTLINK_EVT_SCAN = 0x46,
    /// A full band scope sweep, as HOSTLINK_SCOPE_READ. HOSTLINK_SCOPE_EVENTS.
    HOSTLINK_EVT_SCOPE = 0x47,
    /// The fox hunt state, as HOSTLINK_FOX_GET. HOSTLINK_FOX_EVENTS.
    HOSTLINK_EVT_FOX_HUNT = 0x48,
    /// Kind (1), enum hostlinkSstvEvent, then the HOSTLINK_CMD_SSTV status:
    /// an SSTV picture started or ended. Sent whatever the event mask, as
    /// pictures are minutes apart.
    HOSTLINK_EVT_SSTV = 0x49,
    /// Records appended since boot (4), then the newest record (32), after
    /// HOSTLINK_LOG_EVENTS.
    HOSTLINK_EVT_LOG = 0x4A,
    /// Change (1), enum dualEvent, then the response of
    /// HOSTLINK_DUAL_STATUS: a side shown, a signal held or alerted on the
    /// other side, dual watch on or off. HOSTLINK_EVENTS_DUAL_WATCH.
    HOSTLINK_EVT_DUAL_WATCH = 0x4B,
    /// The payload of HOSTLINK_C6000_STATUS, whenever a symbol
    /// transmission or an FM copy starts or ends, or the copy restarts.
    /// HOSTLINK_EVENTS_C6000.
    HOSTLINK_EVT_C6000 = 0x4C,
    /// hostlink_recorderStatus(), whenever the recorder's state, flags or
    /// file change: a few per over, sent whatever the event mask.
    HOSTLINK_EVT_RECORDER = 0x4D,
    /// A received AX.25 UI frame: addresses, control, PID, information, as
    /// KISS carries it. Sent whatever the event mask, from HOSTLINK_KISS_START
    /// to HOSTLINK_KISS_STOP.
    HOSTLINK_EVT_KISS = 0x4E,
    /// A received frame, undecoded: type (1, enum hotspotFrame), data. Sent
    /// whatever the event mask, from HOSTLINK_HOTSPOT_START to _STOP.
    HOSTLINK_EVT_HOTSPOT = 0x4F,
};

/**
 * Pixel formats of HOSTLINK_EVT_SCREEN.
 */
enum hostlinkScreenFormat {
    /// Runs of count (1, 1 - 255), pixel (2, RGB565: red in bits 11 - 15).
    HOSTLINK_SCREEN_RGB565_RLE = 0,
    /// Rows of width / 8 bytes, a set bit a lit pixel, first pixel in bit 0.
    HOSTLINK_SCREEN_BW = 1,
};

/**
 * Events the PC enables.
 */
enum hostlinkEventMask {
    HOSTLINK_EVENTS_MESSAGES = 0x01,   ///< Received text messages.
    HOSTLINK_EVENTS_DMR_DATA = 0x02,   ///< Received DMR data packets.
    HOSTLINK_EVENTS_SPY = 0x04,        ///< Voice frames and data bursts.
    HOSTLINK_EVENTS_SCREEN = 0x08,     ///< Screen mirror.
    HOSTLINK_EVENTS_AUDIO = 0x10,      ///< Received audio.
    HOSTLINK_EVENTS_SCAN = 0x20,       ///< Scan stops and resumes.
    HOSTLINK_EVENTS_DUAL_WATCH = 0x40, ///< Dual watch changes.
    HOSTLINK_EVENTS_C6000 = 0x80,      ///< HR_C6000 modem sessions.
};

/**
 * Spy event fields.
 */
enum hostlinkSpyField {
    HOSTLINK_SPY_RX = 0,         ///< Direction: received.
    HOSTLINK_SPY_TX = 1,         ///< Direction: sent.
    HOSTLINK_SPY_VOICE = 0,      ///< Kind: 9-byte voice frame.
    HOSTLINK_SPY_DATA_BURST = 1, ///< Kind: 12-byte data burst; info is its
                                 ///< data type, bit 7 set if its CRC is bad.
};

/**
 * A frame crossing the DMR chip, for HOSTLINK_EVT_SPY.
 */
struct hostlinkSpy {
    uint32_t src;                     ///< Source ID of the call.
    uint32_t dst;                     ///< Destination of the call.
    uint8_t dir;                      ///< HOSTLINK_SPY_RX or _TX.
    uint8_t kind;                     ///< HOSTLINK_SPY_VOICE or _DATA_BURST.
    uint8_t fid;                      ///< Feature set ID of the call.
    uint8_t info;                     ///< See enum hostlinkSpyField.
    uint8_t len;                      ///< Bytes in data.
    uint8_t data[DMR_DATA_BLOCK_MAX]; ///< Frame.
};

/**
 * Start the host link thread. Call once, after the USB serial port is
 * initialised.
 *
 * @return 0 on success, -ENOMEM if the thread cannot be started.
 */
int hostlink_init(void);

/**
 * Answer a frame from the network that came without a login: a ping as ever,
 * anything else with HOSTLINK_EACCES. From any thread.
 *
 * @param data: the frame, encoded, in one datagram.
 * @param len: its length.
 * @param out: the answer, encoded; as long as data, and 128 bytes at least.
 * @return bytes of the answer, 0 if data is no frame.
 */
size_t hostlink_refuse(const uint8_t *data, const size_t len, uint8_t *out);

/**
 * Count of the frames the PC sent, to see whether it uses the radio.
 *
 * @return the count, wrapping.
 */
uint32_t hostlink_frames(void);

/**
 * Run a command as if the PC had sent it, for the scripts. On the host link
 * thread only.
 *
 * @param cmd: enum hostlinkCmd.
 * @param arg: its payload.
 * @param len: bytes in arg.
 * @return the status of the command; its response is dropped.
 */
int hostlink_run(const uint8_t cmd, const uint8_t *arg, const size_t len);

/*
 * Functions below are called from the rtx thread, by the DMR operating mode:
 * they never block for long. They do nothing before hostlink_init().
 */

/**
 * Take the packet the PC asked to send, if any.
 *
 * @param pkt: destination; src is left to the caller.
 * @param raw: set if pkt->data holds burst payloads, to send as they are.
 * @return true if a packet was taken.
 */
bool hostlink_takeDmrTx(struct dmrDataPacket *pkt, bool *raw);

/**
 * Report the end of the transmission of the packet taken.
 *
 * @param result: 0 if sent, a negative errno value otherwise.
 */
void hostlink_dmrTxDone(const int result);

/**
 * Forward a received DMR data packet to the PC, if it asked for them.
 *
 * @param pkt: received packet.
 */
void hostlink_dmrRx(const struct dmrDataPacket *pkt);

/**
 * @return true if the PC asked for the spy events.
 */
bool hostlink_spyEnabled(void);

/**
 * Forward a frame crossing the DMR chip to the PC. Dropped when the queue is
 * full.
 *
 * @param spy: frame and call information.
 */
void hostlink_spy(const struct hostlinkSpy *spy);

/**
 * @return true while the PC holds the PTT.
 */
bool hostlink_ptt(void);

/**
 * Whether keys came from the PC or the network just now: what only the user
 * at the radio may do has to wait then.
 *
 * @return true for some seconds after the last one.
 */
bool hostlink_keysActive(void);

/*
 * Functions below are called from the codec threads.
 */

/**
 * Take an audio frame of the PC, to transmit.
 *
 * @param pcm: destination, HOSTLINK_AUDIO_SAMPLES samples.
 * @return true if a frame was taken.
 */
bool hostlink_takeAudio(int16_t *pcm);

/**
 * Forward a frame of received audio to the PC, if it asked for it.
 *
 * @param pcm: HOSTLINK_AUDIO_SAMPLES samples.
 */
void hostlink_audioRx(const int16_t *pcm);

/**
 * Called from the UI thread once the screen is rendered: the screen mirror
 * sends the rows that changed.
 */
void hostlink_screenUpdated(void);

/**
 * Hand a request to the UI (enum hostRequest in core/state.h), for the
 * feature commands of the host link. Called with state_mutex held, which it
 * releases.
 *
 * @param request: the request.
 * @param freq: its frequency, Hz, if it has one.
 * @return 0, -EBUSY while the UI has not taken the previous request, or
 * -ENOTSUP on a radio without such requests.
 */
int hostlink_uiRequest(const uint8_t request, const uint32_t freq);

/**
 * @param freq: frequency, Hz.
 * @return true if it is inside one of the radio's bands, the check of
 * HOSTLINK_CMD_SET_FREQ.
 */
bool hostlink_freqOk(const uint32_t freq);

/**
 * Number of a result on the host link. The C library of the radios numbers
 * some errors differently from Linux, some beyond what a byte holds.
 *
 * @param result: 0 or a negative errno value of this C library.
 * @return 0 or minus an enum hostlinkStatus value, -HOSTLINK_EIO for an
 * error without one.
 */
int8_t hostlink_status(const int result);

#ifdef __cplusplus
}
#endif

#endif // HOSTLINK_H
