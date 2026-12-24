/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/fs.h"
#include "core/msc.h"

/*
 * Values from the USB Mass Storage Class Bulk-Only Transport 1.0 (CBW and
 * CSW, 5.1 and 5.2) and from SCSI SPC-3 and SBC-2 (operation codes, sense
 * keys and additional sense codes), https://www.usb.org/document-library/
 * mass-storage-bulk-only-10 and https://www.t10.org.
 */

#define CBW_SIGNATURE 0x43425355u ///< "USBC", little endian.
#define CSW_SIGNATURE 0x53425355u ///< "USBS", little endian.
#define CBW_FLAG_IN 0x80          ///< bmCBWFlags: data from the device.
#define CB_MAX 16                 ///< Bytes of a command block.
#define REPLY_MAX 36              ///< Bytes of the longest short answer.
#define SECTORS_PER_CHUNK (MSC_CHUNK_SIZE / MSC_SECTOR_SIZE)
#define CHUNKS_PER_DIR 64         ///< Chunk files in a directory of the disk.
#define CHUNK_PATH_MAX 32 ///< Room for any path chunkPath() makes.

enum scsiOp {
    SCSI_TEST_UNIT_READY = 0x00,
    SCSI_REQUEST_SENSE = 0x03,
    SCSI_INQUIRY = 0x12,
    SCSI_MODE_SENSE_6 = 0x1A,
    SCSI_START_STOP_UNIT = 0x1B,
    SCSI_PREVENT_ALLOW = 0x1E,
    SCSI_READ_FORMAT_CAPACITIES = 0x23,
    SCSI_READ_CAPACITY_10 = 0x25,
    SCSI_READ_10 = 0x28,
    SCSI_WRITE_10 = 0x2A,
    SCSI_VERIFY_10 = 0x2F,
    SCSI_SYNCHRONIZE_CACHE_10 = 0x35,
    SCSI_MODE_SENSE_10 = 0x5A,
};

enum scsiSenseKey {
    SENSE_NONE = 0x00,
    SENSE_NOT_READY = 0x02,
    SENSE_MEDIUM_ERROR = 0x03,
    SENSE_ILLEGAL_REQUEST = 0x05,
};

enum scsiAsc {
    ASC_NONE = 0x00,
    ASC_WRITE_ERROR = 0x0C,
    ASC_UNRECOVERED_READ_ERROR = 0x11,
    ASC_INVALID_OPCODE = 0x20,
    ASC_LBA_OUT_OF_RANGE = 0x21,
    ASC_INVALID_FIELD_IN_CDB = 0x24,
    ASC_MEDIUM_NOT_PRESENT = 0x3A,
};

enum cswStatus {
    CSW_PASSED = 0,
    CSW_FAILED = 1,
    CSW_PHASE_ERROR = 2,
};

/*
 * What the data phase carries: a short answer from reply[], sectors of the
 * disk, or nothing to keep (data of a failed command, or past the end).
 */
enum dataKind {
    DATA_REPLY = 0,
    DATA_SECTORS,
    DATA_DROP,
};

static uint8_t *chunk;       ///< MSC_CHUNK_SIZE bytes, NULL while closed.
static uint32_t sectors;     ///< Sectors of the open disk.
static uint32_t tag;         ///< dCBWTag of the command.
static uint32_t hostLength;  ///< dCBWDataTransferLength.
static uint32_t length;      ///< Bytes of the data phase the command uses.
static uint32_t done;        ///< Bytes of the data phase moved so far.
static uint32_t firstSector; ///< First sector of a READ or WRITE.
static int32_t chunkIndex;   ///< Chunk in the buffer, -1 for none.
static uint8_t reply[REPLY_MAX];
static enum mscPhase phase;
static enum dataKind kind;
static uint8_t status;   ///< enum cswStatus.
static uint8_t senseKey; ///< Sense of the last failed command.
static uint8_t asc;
static bool dirty;       ///< The buffer holds data not yet in its file.
static bool ejected;     ///< START STOP UNIT asked to eject.

static uint32_t getBe32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16)
         | ((uint32_t)p[2] << 8) | p[3];
}

static uint32_t getLe32(const uint8_t *p)
{
    return ((uint32_t)p[3] << 24) | ((uint32_t)p[2] << 16)
         | ((uint32_t)p[1] << 8) | p[0];
}

static void putBe32(uint8_t *p, const uint32_t v)
{
    p[0] = v >> 24;
    p[1] = v >> 16;
    p[2] = v >> 8;
    p[3] = v;
}

static void putLe32(uint8_t *p, const uint32_t v)
{
    p[0] = v;
    p[1] = v >> 8;
    p[2] = v >> 16;
    p[3] = v >> 24;
}

static void chunkPath(char *path, const size_t size, const uint32_t index)
{
    snprintf(path, size, MSC_DISK_DIR "/%02x/%02x",
             (unsigned)(index / CHUNKS_PER_DIR),
             (unsigned)(index % CHUNKS_PER_DIR));
}

/*
 * Read a chunk into the buffer: a missing file is a chunk of zeros, a short
 * one ends in zeros.
 */
static int loadChunk(const uint32_t index)
{
    char path[CHUNK_PATH_MAX];
    struct fsFile *file;
    int ret;

    chunkPath(path, sizeof(path), index);
    memset(chunk, 0x00, MSC_CHUNK_SIZE);
    chunkIndex = -1;

    ret = fs_open(&file, path, FS_O_READ);
    if (ret == -ENOENT) {
        chunkIndex = index;
        return 0;
    }
    if (ret < 0)
        return ret;

    ret = fs_read(file, chunk, MSC_CHUNK_SIZE);
    fs_close(file);
    if (ret < 0)
        return ret;

    chunkIndex = index;
    return 0;
}

static bool chunkIsZero(void)
{
    for (size_t i = 0; i < MSC_CHUNK_SIZE; i++) {
        if (chunk[i] != 0x00)
            return false;
    }

    return true;
}

/*
 * Write the buffer back to its file, a whole new file closed before this
 * returns; a chunk of zeros is removed instead.
 */
static int storeChunk(void)
{
    char path[CHUNK_PATH_MAX];
    struct fsFile *file;
    int ret;

    if (!dirty)
        return 0;

    chunkPath(path, sizeof(path), chunkIndex);
    if (chunkIsZero()) {
        ret = fs_remove(path);
        if (ret == -ENOENT)
            ret = 0;
        goto exit;
    }

    ret = fs_open(&file, path, FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC);
    if (ret == -ENOENT) {
        // The chunk's directory, made with its first chunk
        char dir[CHUNK_PATH_MAX];

        snprintf(dir, sizeof(dir), MSC_DISK_DIR "/%02x",
                 (unsigned)(chunkIndex / CHUNKS_PER_DIR));
        ret = fs_mkdir(dir);
        if (ret == 0)
            ret = fs_open(&file, path, FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC);
    }
    if (ret < 0)
        goto exit;

    ret = fs_write(file, chunk, MSC_CHUNK_SIZE);
    int closed = fs_close(file);
    if (ret >= 0)
        ret = closed;

exit:
    if (ret < 0)
        chunkIndex = -1; // The buffer no longer matches the file
    dirty = false;
    return ret;
}

static void fail(const uint8_t key, const uint8_t code)
{
    status = CSW_FAILED;
    senseKey = key;
    asc = code;
}

/*
 * Answer with reply[0..size), as much of it as the PC asked for.
 */
static void answer(const size_t size)
{
    kind = DATA_REPLY;
    length = (size < hostLength) ? size : hostLength;
}

static void inquiry(void)
{
    static const char ident[] = "OpenRTX USB Disk        1.0 ";

    memset(reply, 0x00, 8);
    reply[1] = 0x80; // Removable
    reply[2] = 0x04; // SPC-2
    reply[3] = 0x02; // Response data format
    reply[4] = 36 - 5;
    memcpy(&reply[8], ident, 28);
    answer(36);
}

static void requestSense(void)
{
    memset(reply, 0x00, 18);
    reply[0] = 0x70; // Current error, fixed format
    reply[2] = senseKey;
    reply[7] = 18 - 8;
    reply[12] = asc;
    senseKey = SENSE_NONE;
    asc = ASC_NONE;
    answer(18);
}

static void readCapacity(void)
{
    putBe32(&reply[0], sectors - 1);
    putBe32(&reply[4], MSC_SECTOR_SIZE);
    answer(8);
}

static void readFormatCapacities(void)
{
    memset(reply, 0x00, 12);
    reply[3] = 8; // Capacity list length
    putBe32(&reply[4], sectors);
    putBe32(&reply[8], MSC_SECTOR_SIZE);
    reply[8] = 0x02; // Formatted media, over the top byte of the size
    answer(12);
}

static void modeSense(const bool ten)
{
    // Mode parameter header only, no block descriptor, not write protected
    memset(reply, 0x00, 8);
    if (ten) {
        reply[1] = 8 - 2;
        answer(8);
    } else {
        reply[0] = 4 - 1;
        answer(4);
    }
}

static void readWrite(const uint8_t *cb)
{
    uint32_t lba = getBe32(&cb[2]);
    uint32_t count = ((uint32_t)cb[7] << 8) | cb[8];

    if (ejected) {
        fail(SENSE_NOT_READY, ASC_MEDIUM_NOT_PRESENT);
        return;
    }
    if ((lba > sectors) || (count > (sectors - lba))) {
        fail(SENSE_ILLEGAL_REQUEST, ASC_LBA_OUT_OF_RANGE);
        return;
    }

    uint32_t bytes = count * MSC_SECTOR_SIZE;
    if (hostLength < bytes) {
        // BOT 6.7: the PC expects less than the command moves
        status = CSW_PHASE_ERROR;
        return;
    }

    kind = DATA_SECTORS;
    firstSector = lba;
    length = bytes;
}

static void execute(const uint8_t *cb)
{
    switch (cb[0]) {
        case SCSI_TEST_UNIT_READY:
            if (ejected)
                fail(SENSE_NOT_READY, ASC_MEDIUM_NOT_PRESENT);
            break;
        case SCSI_REQUEST_SENSE:
            requestSense();
            break;
        case SCSI_INQUIRY:
            inquiry();
            break;
        case SCSI_MODE_SENSE_6:
            modeSense(false);
            break;
        case SCSI_MODE_SENSE_10:
            modeSense(true);
            break;
        case SCSI_START_STOP_UNIT:
            // LOEJ set, START clear: eject
            if ((cb[4] & 0x03) == 0x02)
                ejected = true;
            break;
        case SCSI_PREVENT_ALLOW:
        case SCSI_VERIFY_10:
        case SCSI_SYNCHRONIZE_CACHE_10:
            // Every WRITE is on the file system before its status
            break;
        case SCSI_READ_FORMAT_CAPACITIES:
            readFormatCapacities();
            break;
        case SCSI_READ_CAPACITY_10:
            readCapacity();
            break;
        case SCSI_READ_10:
            readWrite(cb);
            break;
        case SCSI_WRITE_10:
            readWrite(cb);
            break;
        default:
            fail(SENSE_ILLEGAL_REQUEST, ASC_INVALID_OPCODE);
            break;
    }
}

uint32_t msc_diskSectors(const uint8_t index)
{
    uint32_t bytes = (uint32_t)1024 * 1024 << (index % MSC_DISK_SIZES);

    return bytes / MSC_SECTOR_SIZE;
}

static int readInfo(uint32_t *count)
{
    struct fsFile *file;
    uint8_t raw[4];

    int ret = fs_open(&file, MSC_DISK_INFO, FS_O_READ);
    if (ret < 0)
        return ret;

    ret = fs_read(file, raw, sizeof(raw));
    fs_close(file);
    if (ret != (int)sizeof(raw))
        return (ret < 0) ? ret : -EINVAL;

    *count = getLe32(raw);
    return 0;
}

static int makeDisk(const uint32_t count)
{
    struct fsFile *file;
    uint8_t raw[4];

    int ret = fs_mkdir("/usb");
    if ((ret < 0) && (ret != -EEXIST))
        return ret;

    ret = fs_mkdir(MSC_DISK_DIR);
    if ((ret < 0) && (ret != -EEXIST))
        return ret;

    ret = fs_open(&file, MSC_DISK_INFO, FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC);
    if (ret < 0)
        return ret;

    putLe32(raw, count);
    ret = fs_write(file, raw, sizeof(raw));
    int closed = fs_close(file);

    return (ret < 0) ? ret : closed;
}

int msc_open(const uint32_t newSectors)
{
    uint32_t count;

    if (!fs_isMounted())
        return -ENODEV;

    int ret = readInfo(&count);
    if (ret == -ENOENT) {
        count = newSectors;
        ret = makeDisk(count);
    }
    if (ret < 0)
        return ret;

    // A size past the chunk names or not in whole chunks is not ours
    uint32_t chunks = count / SECTORS_PER_CHUNK;
    if ((count == 0) || ((count % SECTORS_PER_CHUNK) != 0)
        || (chunks > (CHUNKS_PER_DIR * 256)))
        return -EINVAL;

    chunk = malloc(MSC_CHUNK_SIZE);
    if (chunk == NULL)
        return -ENOMEM;

    sectors = count;
    chunkIndex = -1;
    dirty = false;
    ejected = false;
    senseKey = SENSE_NONE;
    asc = ASC_NONE;
    msc_reset();

    return 0;
}

void msc_close(void)
{
    storeChunk();
    free(chunk);
    chunk = NULL;
    sectors = 0;
}

uint32_t msc_sectors(void)
{
    return sectors;
}

int msc_command(const uint8_t *cbw, const size_t len)
{
    if ((len != MSC_CBW_SIZE) || (getLe32(cbw) != CBW_SIGNATURE))
        return -EINVAL;

    uint8_t lun = cbw[13] & 0x0F;
    uint8_t cbLength = cbw[14] & 0x1F;
    if ((lun != 0) || (cbLength == 0) || (cbLength > CB_MAX))
        return -EINVAL;

    tag = getLe32(&cbw[4]);
    hostLength = getLe32(&cbw[8]);
    bool hostIn = (cbw[12] & CBW_FLAG_IN) != 0;
    length = 0;
    done = 0;
    status = CSW_PASSED;
    kind = DATA_DROP;

    const uint8_t *cb = &cbw[15];
    execute(cb);

    bool deviceIn = (cb[0] != SCSI_WRITE_10);
    if ((length > 0) && (hostIn != deviceIn)) {
        // BOT 6.7 cases 8 and 10: the PC moves data the other way
        status = CSW_PHASE_ERROR;
        length = 0;
        kind = DATA_DROP;
    }

    if (hostLength == 0)
        phase = MSC_PHASE_STATUS;
    else if (hostIn)
        phase = (length > 0) ? MSC_PHASE_DATA_IN : MSC_PHASE_STATUS;
    else
        phase = MSC_PHASE_DATA_OUT;

    return 0;
}

enum mscPhase msc_phase(void)
{
    return phase;
}

size_t msc_dataIn(uint8_t *buf, const size_t max)
{
    size_t n = length - done;

    if (n > max)
        n = max;

    if (kind == DATA_REPLY) {
        memcpy(buf, &reply[done], n);
    } else {
        uint32_t offset = firstSector * MSC_SECTOR_SIZE + done;
        uint32_t index = offset / MSC_CHUNK_SIZE;
        uint32_t inChunk = offset % MSC_CHUNK_SIZE;

        if (n > (MSC_CHUNK_SIZE - inChunk))
            n = MSC_CHUNK_SIZE - inChunk;

        // A WRITE stores its last chunk before its status: nothing is dirty
        if (((int32_t)index != chunkIndex) && (loadChunk(index) < 0)) {
            fail(SENSE_MEDIUM_ERROR, ASC_UNRECOVERED_READ_ERROR);
            length = done;
            phase = MSC_PHASE_STATUS;
            return 0;
        }

        memcpy(buf, &chunk[inChunk], n);
    }

    done += n;
    if (done >= length)
        phase = MSC_PHASE_STATUS;

    return n;
}

void msc_dataOut(const uint8_t *buf, const size_t len)
{
    size_t used = 0;

    while ((kind == DATA_SECTORS) && (used < len) && (done < length)) {
        uint32_t offset = firstSector * MSC_SECTOR_SIZE + done;
        uint32_t index = offset / MSC_CHUNK_SIZE;
        uint32_t inChunk = offset % MSC_CHUNK_SIZE;
        size_t n = len - used;

        if (n > (MSC_CHUNK_SIZE - inChunk))
            n = MSC_CHUNK_SIZE - inChunk;
        if (n > (length - done))
            n = length - done;

        if ((int32_t)index != chunkIndex) {
            int ret = storeChunk();
            // A whole chunk to come needs no read of the old one
            bool whole = (inChunk == 0) && ((length - done) >= MSC_CHUNK_SIZE);
            if (ret == 0) {
                if (whole)
                    chunkIndex = index;
                else
                    ret = loadChunk(index);
            }
            if (ret < 0) {
                fail(SENSE_MEDIUM_ERROR, ASC_WRITE_ERROR);
                kind = DATA_DROP;
                break;
            }
        }

        memcpy(&chunk[inChunk], &buf[used], n);
        dirty = true;
        used += n;
        done += n;
    }

    // Bytes past what the command uses, or of a failed one, are dropped
    done += len - used;

    if (done >= hostLength) {
        if ((kind == DATA_SECTORS) && (storeChunk() < 0))
            fail(SENSE_MEDIUM_ERROR, ASC_WRITE_ERROR);
        phase = MSC_PHASE_STATUS;
    }
}

uint32_t msc_dataLeft(void)
{
    return hostLength - done;
}

uint32_t msc_residue(void)
{
    return hostLength - length;
}

void msc_status(uint8_t *csw)
{
    putLe32(&csw[0], CSW_SIGNATURE);
    putLe32(&csw[4], tag);
    putLe32(&csw[8], msc_residue());
    csw[12] = status;
    phase = MSC_PHASE_COMMAND;
}

void msc_reset(void)
{
    phase = MSC_PHASE_COMMAND;
    kind = DATA_DROP;
    length = 0;
    done = 0;
    hostLength = 0;
}

bool msc_ejected(void)
{
    return ejected;
}
