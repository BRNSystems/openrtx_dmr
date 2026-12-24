/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef MSC_H
#define MSC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * USB disk: the mass storage Bulk-Only Transport and its SCSI commands over
 * a disk kept as chunk files on the file system (docs/specs/flash-files.md
 * "Mass storage"). Hardware-agnostic: the USB class driver moves the
 * packets and calls these functions, all from one thread. The disk is
 * reached only through core/fs.h, on the files under MSC_DISK_DIR.
 */

#define MSC_SECTOR_SIZE 512            ///< Bytes of a sector.
#define MSC_CHUNK_SIZE 4096            ///< Bytes of a chunk file.
#define MSC_CBW_SIZE 31                ///< Bytes of a Command Block Wrapper.
#define MSC_CSW_SIZE 13                ///< Bytes of a Command Status Wrapper.
#define MSC_DISK_DIR "/usb/disk"       ///< The disk's chunk directories.
#define MSC_DISK_INFO "/usb/disk/info" ///< The disk's sector count, u32.
#define MSC_DISK_SIZES 4               ///< Choices of settings_t usb_disk_size.

/**
 * Phase of the transport, what the class driver does next.
 */
enum mscPhase {
    MSC_PHASE_COMMAND = 0, ///< Receive a CBW, give it to msc_command().
    MSC_PHASE_DATA_IN,     ///< Send what msc_dataIn() gives.
    MSC_PHASE_DATA_OUT,    ///< Receive data, give it to msc_dataOut().
    MSC_PHASE_STATUS,      ///< Send the CSW of msc_status().
};

/**
 * @param index: settings_t usb_disk_size, below MSC_DISK_SIZES.
 * @return sectors of a new disk: 1, 2, 4 or 8 MB.
 */
uint32_t msc_diskSectors(const uint8_t index);

/**
 * Open the disk, making it (directories and info file) when missing. An
 * existing disk keeps its own size. Allocates the chunk buffer.
 *
 * @param sectors: the size of a new disk, a multiple of the chunk.
 * @return 0 on success, -ENODEV without a volume, -ENOMEM, or the file
 * system's error.
 */
int msc_open(const uint32_t sectors);

/**
 * Close the disk and free the buffer. A WRITE's data is already on the
 * file system when its status was sent.
 */
void msc_close(void);

/**
 * @return the disk's sector count, 0 when closed.
 */
uint32_t msc_sectors(void);

/**
 * Start a command from a CBW received in the command phase.
 *
 * @param cbw: the bytes received.
 * @param len: their count.
 * @return 0, or -EINVAL for a CBW that is not valid or not meaningful: the
 * class driver stalls both endpoints until a reset (msc_reset()).
 */
int msc_command(const uint8_t *cbw, const size_t len);

/**
 * @return the phase the transport is in.
 */
enum mscPhase msc_phase(void);

/**
 * Next data to send in the data-in phase.
 *
 * @param buf: where to put it.
 * @param max: at most this many bytes, a packet.
 * @return bytes put; the phase goes to MSC_PHASE_STATUS after the last.
 */
size_t msc_dataIn(uint8_t *buf, const size_t max);

/**
 * Data received in the data-out phase. Bytes past what the command uses,
 * or of a failed command, are dropped.
 *
 * @param buf: the bytes received.
 * @param len: their count.
 */
void msc_dataOut(const uint8_t *buf, const size_t len);

/**
 * @return bytes the PC still has to send in the data-out phase: the class
 * driver arms its endpoint for at most this many, so that a transfer never
 * waits past the data phase.
 */
uint32_t msc_dataLeft(void);

/**
 * @return bytes of the data phase the device did not use: after a data-in
 * phase that ends on a whole packet with a residue, the class driver sends
 * a zero-length packet.
 */
uint32_t msc_residue(void);

/**
 * Build the CSW of the command and go back to the command phase.
 *
 * @param csw: MSC_CSW_SIZE bytes.
 */
void msc_status(uint8_t *csw);

/**
 * Bulk-Only Mass Storage Reset: drop the command in progress, keeping the
 * data already written.
 */
void msc_reset(void);

/**
 * @return true once the PC ejected the disk (START STOP UNIT).
 */
bool msc_ejected(void);

#ifdef __cplusplus
}
#endif

#endif // MSC_H
