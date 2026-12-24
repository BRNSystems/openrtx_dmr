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
#define HOSTLINK_MAX_BURSTS 42     ///< Bursts of HOSTLINK_CMD_SEND_DMR_BURSTS.
#define HOSTLINK_AUDIO_SAMPLES 160 ///< Samples of an audio frame, 20 ms.
#define HOSTLINK_PTT_HOLD_MS 2000  ///< PC PTT without news before release.
#define HOSTLINK_NVM_READ_MAX 512  ///< Bytes of HOSTLINK_CMD_NVM_READ.
#define HOSTLINK_NVM_WRITE_MAX 256 ///< Bytes of HOSTLINK_CMD_NVM_WRITE.
#define HOSTLINK_FS_READ_MAX 512   ///< Bytes of HOSTLINK_CMD_FS_READ.
#define HOSTLINK_FS_WRITE_MAX 256  ///< Bytes of HOSTLINK_CMD_FS_WRITE.
#define HOSTLINK_FS_FORMAT_WORD "FORMAT" ///< Confirms HOSTLINK_CMD_FS_FORMAT.
#define HOSTLINK_CPS_READ_MAX 512        ///< Bytes of HOSTLINK_CMD_CPS_READ.
#define HOSTLINK_CPS_ZONE_MAX 64         ///< Channels of a zone in CPS_READ.
#define HOSTLINK_CPS_RXGROUP_MAX 32      ///< IDs of an RX group in CPS_READ.

/**
 * Errors, in response and HOSTLINK_EVT_DMR_TX_DONE status bytes, negated:
 * the Linux errno numbers, the same whatever the radio's C library numbers
 * them.
 */
enum hostlinkStatus {
    HOSTLINK_OK = 0,
    HOSTLINK_EPERM = 1,         ///< Not in the right mode.
    HOSTLINK_ENOENT = 2,        ///< No such NVM area or file.
    HOSTLINK_EIO = 5,           ///< Any other error.
    HOSTLINK_EBADF = 9,         ///< File not open for that.
    HOSTLINK_EAGAIN = 11,       ///< Try again.
    HOSTLINK_ENOMEM = 12,       ///< Out of memory.
    HOSTLINK_EBUSY = 16,        ///< Queue full, send again later.
    HOSTLINK_EEXIST = 17,       ///< The file exists.
    HOSTLINK_ENODEV = 19,       ///< No file system mounted.
    HOSTLINK_ENOTDIR = 20,      ///< Not a directory.
    HOSTLINK_EISDIR = 21,       ///< Is a directory.
    HOSTLINK_EINVAL = 22,       ///< Bad payload.
    HOSTLINK_EFBIG = 27,        ///< File too large.
    HOSTLINK_ENOSPC = 28,       ///< File system full.
    HOSTLINK_ERANGE = 34,       ///< Frequency out of the radio's bands.
    HOSTLINK_ENAMETOOLONG = 36, ///< File name too long.
    HOSTLINK_ENOTEMPTY = 39,    ///< Directory not empty.
    HOSTLINK_ENOTSUP = 95,      ///< Unknown command, or not on this radio.
    HOSTLINK_ETIMEDOUT = 110,   ///< The repeater did not answer.
    HOSTLINK_ECANCELED = 125,   ///< The mode was left before sending.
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
    /// caller (4), events enabled (1).
    HOSTLINK_CMD_STATUS = 0x02,
    /// RX frequency, TX frequency in Hz (4 + 4); TX 0 is the RX frequency.
    HOSTLINK_CMD_SET_FREQ = 0x03,
    /// Operating mode (1), enum opmode.
    HOSTLINK_CMD_SET_MODE = 0x04,
    /// Colour code (1), timeslot (1): the channel must be in DMR or DMR2.
    HOSTLINK_CMD_SET_DMR = 0x05,
    /// TX power in mW (4).
    HOSTLINK_CMD_SET_POWER = 0x06,
    /// Events to send (1), enum hostlinkEventMask.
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
    /// Transport (1), enum sms_transport, destination (4), text: DMR, in
    /// the format of the transport (TMS, DMR Standard, ETSI, Hytera,
    /// Defined), on the current DMR or DMR2 channel; CW, Hellschreiber or DTMF digits
    /// (destination ignored) in the CW mode, then back to the mode in use;
    /// M17 (destination ignored, text: callsign, null byte, message) in the
    /// M17 mode, then back.
    HOSTLINK_CMD_SEND_SMS = 0x10,
    /// Destination (4), SAP (1), flags (1, bit 0: group), packet: sent as an
    /// unconfirmed DMR data packet. Completion in HOSTLINK_EVT_DMR_TX_DONE.
    HOSTLINK_CMD_SEND_DMR_DATA = 0x11,
    /// Burst payloads, 12 bytes each: a data header, then rate 1/2 blocks,
    /// sent as they are. Completion in HOSTLINK_EVT_DMR_TX_DONE.
    HOSTLINK_CMD_SEND_DMR_BURSTS = 0x12,
    /// Keys (4), enum key, flags (1, bit 0: long press): a key press, as
    /// from the keypad.
    HOSTLINK_CMD_KEY = 0x20,
    /// -: the next HOSTLINK_EVT_SCREEN events carry the whole screen.
    HOSTLINK_CMD_SCREEN = 0x21,
    /// On (1): DMR and DMR2 transmit, with the PC's audio. Released after
    /// HOSTLINK_PTT_HOLD_MS without HOSTLINK_CMD_PTT or audio.
    HOSTLINK_CMD_PTT = 0x22,
    /// HOSTLINK_AUDIO_SAMPLES samples, 16 bit signed, 8 kHz: transmitted in
    /// place of the microphone while the PC holds the PTT. -EBUSY when the
    /// queue is full: send it again.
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
    /// other offset must be the file's size, else -EINVAL.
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
 * Flags of HOSTLINK_CMD_NVM_INFO.
 */
enum hostlinkNvmFlag {
    HOSTLINK_NVM_WRITE = 0x01, ///< The PC may write the area.
    HOSTLINK_NVM_ERASE = 0x02, ///< Erase before writing.
};

/**
 * Events, from the radio.
 */
enum hostlinkEvent {
    /// Transport (1), source (4), destination (4), text: any messenger
    /// transport. HOSTLINK_EVENTS_MESSAGES.
    HOSTLINK_EVT_MESSAGE = 0x40,
    /// Source (4), destination (4), SAP (1), flags (1, bit 0: group), packet:
    /// a DMR data packet received. HOSTLINK_EVENTS_DMR_DATA.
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
    HOSTLINK_EVENTS_MESSAGES = 0x01, ///< Received text messages.
    HOSTLINK_EVENTS_DMR_DATA = 0x02, ///< Received DMR data packets.
    HOSTLINK_EVENTS_SPY = 0x04,      ///< Voice frames and data bursts.
    HOSTLINK_EVENTS_SCREEN = 0x08,   ///< Screen mirror.
    HOSTLINK_EVENTS_AUDIO = 0x10,    ///< Received audio.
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
    uint32_t src;                       ///< Source ID of the call.
    uint32_t dst;                       ///< Destination of the call.
    uint8_t dir;                        ///< HOSTLINK_SPY_RX or _TX.
    uint8_t kind;                       ///< HOSTLINK_SPY_VOICE or _DATA_BURST.
    uint8_t fid;                        ///< Feature set ID of the call.
    uint8_t info;                       ///< See enum hostlinkSpyField.
    uint8_t len;                        ///< Bytes in data.
    uint8_t data[DMR_DATA_BLOCK_BYTES]; ///< Frame.
};

/**
 * Allocate the buffers and start the host link thread. Call once, after
 * the USB serial port is initialised.
 *
 * @return 0 on success, -ENOMEM if the buffers or the thread cannot be
 * allocated.
 */
int hostlink_init(void);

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

#ifdef __cplusplus
}
#endif

#endif // HOSTLINK_H
