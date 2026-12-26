/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include "core/fs.h"
#include "core/mtp.h"
#include "core/utils.h"
#include "interfaces/platform.h"

/*
 * MTP 1.1 over the USB still image class transport, written from the MTP
 * 1.1 specification and the USB Still Image Capture Device Definition 1.0
 * (docs/specs/mtp.md). Containers: a 12-byte header (length, type, code,
 * transaction ID), then parameters or a dataset, little endian.
 */

#define HEADER_SIZE 12            ///< Bytes of a container header.
#define DATASET_MAX 512           ///< Bytes of the dataset buffer.
#define MAX_PARAMS 5              ///< Parameters of a command.
#define STORAGE_ID 0x00010001u    ///< The one storage: physical 1, logical 1.
#define ALL 0xFFFFFFFFu           ///< "Any storage", "root" or "all objects".
#define SERIAL_MAX 32             ///< Characters of the serial number.
#define STRING_MAX 255            ///< UTF-16 units of a string, with the NUL.
#define TABLE_FIRST 32            ///< Entries of the first object table.
#define UPLOAD_NAME ".mtp-upload" ///< An upload in progress, at the root.
#define UPLOAD_PATH "/" UPLOAD_NAME
#define VENDOR_EXTENSION "microsoft.com: 1.0; android.com: 1.0; "

enum containerType {
    CONTAINER_COMMAND = 1,
    CONTAINER_DATA = 2,
    CONTAINER_RESPONSE = 3,
};

enum operation {
    OP_GET_DEVICE_INFO = 0x1001,
    OP_OPEN_SESSION = 0x1002,
    OP_CLOSE_SESSION = 0x1003,
    OP_GET_STORAGE_IDS = 0x1004,
    OP_GET_STORAGE_INFO = 0x1005,
    OP_GET_NUM_OBJECTS = 0x1006,
    OP_GET_OBJECT_HANDLES = 0x1007,
    OP_GET_OBJECT_INFO = 0x1008,
    OP_GET_OBJECT = 0x1009,
    OP_DELETE_OBJECT = 0x100B,
    OP_SEND_OBJECT_INFO = 0x100C,
    OP_SEND_OBJECT = 0x100D,
    OP_GET_DEVICE_PROP_DESC = 0x1014,
    OP_GET_DEVICE_PROP_VALUE = 0x1015,
    OP_MOVE_OBJECT = 0x1019,
    OP_GET_PARTIAL_OBJECT = 0x101B,
    OP_GET_OBJECT_PROPS_SUPPORTED = 0x9801,
    OP_GET_OBJECT_PROP_DESC = 0x9802,
    OP_GET_OBJECT_PROP_VALUE = 0x9803,
    OP_SET_OBJECT_PROP_VALUE = 0x9804,
    // Android extension: edit a file in place
    OP_SEND_PARTIAL_OBJECT = 0x95C1,
    OP_GET_PARTIAL_OBJECT_64 = 0x95C2,
    OP_TRUNCATE_OBJECT = 0x95C3,
    OP_BEGIN_EDIT_OBJECT = 0x95C4,
    OP_END_EDIT_OBJECT = 0x95C5,
};

enum response {
    RC_OK = 0x2001,
    RC_GENERAL_ERROR = 0x2002,
    RC_SESSION_NOT_OPEN = 0x2003,
    RC_INVALID_TRANSACTION_ID = 0x2004,
    RC_OPERATION_NOT_SUPPORTED = 0x2005,
    RC_PARAMETER_NOT_SUPPORTED = 0x2006,
    RC_INCOMPLETE_TRANSFER = 0x2007,
    RC_INVALID_STORAGE_ID = 0x2008,
    RC_INVALID_OBJECT_HANDLE = 0x2009,
    RC_DEVICE_PROP_NOT_SUPPORTED = 0x200A,
    RC_STORE_FULL = 0x200C,
    RC_ACCESS_DENIED = 0x200F,
    RC_STORE_NOT_AVAILABLE = 0x2013,
    RC_DEVICE_BUSY = 0x2019,
    RC_NO_VALID_OBJECT_INFO = 0x2015,
    RC_INVALID_PARENT_OBJECT = 0x201A,
    RC_INVALID_PARAMETER = 0x201D,
    RC_SESSION_ALREADY_OPEN = 0x201E,
    RC_INVALID_OBJECT_PROP_CODE = 0xA801,
    RC_INVALID_OBJECT_PROP_VALUE = 0xA803,
    RC_INVALID_DATASET = 0xA806,
    RC_OBJECT_TOO_LARGE = 0xA809,
};

enum format {
    FORMAT_UNDEFINED = 0x3000,
    FORMAT_ASSOCIATION = 0x3001,
    FORMAT_TEXT = 0x3004,
    FORMAT_WAV = 0x3008,
    FORMAT_JPEG = 0x3801,
    FORMAT_BMP = 0x3804,
    FORMAT_PNG = 0x380B,
};

enum property {
    PROP_STORAGE_ID = 0xDC01,
    PROP_OBJECT_FORMAT = 0xDC02,
    PROP_PROTECTION_STATUS = 0xDC03,
    PROP_OBJECT_SIZE = 0xDC04,
    PROP_OBJECT_FILE_NAME = 0xDC07,
    PROP_PARENT_OBJECT = 0xDC0B,
    PROP_PUOID = 0xDC41,
    PROP_NAME = 0xDC44,
    PROP_DEVICE_FRIENDLY_NAME = 0xD402,
};

enum dataType {
    TYPE_UINT16 = 0x0004,
    TYPE_UINT32 = 0x0006,
    TYPE_UINT64 = 0x0008,
    TYPE_UINT128 = 0x000A,
    TYPE_STRING = 0xFFFF,
};

enum storageField {
    STORAGE_FIXED_RAM = 0x0003,
    STORAGE_HIERARCHICAL = 0x0002,
    STORAGE_READ_WRITE = 0x0000,
    ASSOCIATION_FOLDER = 0x0001,
};

/*
 * Offsets in an ObjectInfo dataset.
 */
enum objectInfoField {
    OI_FORMAT = 4,
    OI_SIZE = 8,
    OI_FILENAME = 52,
};

/**
 * Where the bytes of a data in phase come from, after data[].
 */
enum inSource {
    IN_BUFFER,  ///< Only data[].
    IN_FILE,    ///< The open file.
    IN_HANDLES, ///< The handles of the listing filter.
};

/**
 * Where the payload of a data out phase goes.
 */
enum outSink {
    OUT_DISCARD, ///< Nowhere: the operation failed already.
    OUT_DATASET, ///< data[].
    OUT_UPLOAD,  ///< The upload file.
    OUT_EDIT,    ///< The file being edited, at its position.
};

/**
 * An object shown to the PC. Handle n is objects[n - 1].
 */
struct object {
    uint32_t parent;   ///< Handle of the folder, 0 for the root.
    uint8_t type;      ///< enum fsType.
    uint8_t seen  : 1, ///< Found by the folder listing in progress.
        pending   : 1, ///< SendObjectInfo done, the file not yet written.
        _reserved : 6;
    char name[];       ///< NUL terminated.
};

struct mtp {
    struct object **objects;     ///< The table, count entries in use.
    struct fsFile *file;         ///< Open for GetObject or an upload.
    struct fsFile *edit;         ///< Open between Begin- and EndEditObject.
    uint32_t count;              ///< Handles given in the session.
    uint32_t capacity;           ///< Entries of objects.
    uint32_t session;            ///< Session ID, 0 while closed.
    uint32_t transaction;        ///< Transaction ID of the command.
    uint32_t params[MAX_PARAMS]; ///< Parameters, 0 when not given.
    uint32_t respParams[3];      ///< Parameters of the response.
    uint32_t inTotal;            ///< Data in: bytes of the container.
    uint32_t inDone;             ///< Data in: bytes produced.
    uint32_t prefix;             ///< Data in: bytes from data[] first.
    uint32_t cursor;             ///< IN_HANDLES: next table index.
    uint32_t current;            ///< IN_HANDLES: handle being sent.
    uint32_t filterParent;       ///< Listing: ALL, 0 (root) or a folder.
    uint32_t filterFormat;       ///< Listing: 0 for any format.
    uint32_t outTotal;           ///< Data out: bytes of the container.
    uint32_t outDone;            ///< Data out: bytes received.
    uint32_t pending;            ///< Handle of SendObjectInfo, or 0.
    uint32_t editing;            ///< Handle of the edit, or 0.
    size_t dataLen;              ///< Bytes in data[].
    uint16_t code;               ///< Operation of the transaction.
    uint16_t respCode;           ///< Response code.
    uint8_t nResp;               ///< Parameters of the response.
    uint8_t phase;               ///< enum mtpPhase.
    uint8_t source;              ///< enum inSource.
    uint8_t sink;                ///< enum outSink.
    uint8_t overflow : 1,        ///< Data out: dataset past data[].
        fileShort    : 1,        ///< Data in: the file ended early.
        _reserved    : 6;
    uint8_t header[HEADER_SIZE]; ///< Data out: the container header.
    char serial[SERIAL_MAX + 1]; ///< Device serial number.
    char path[FS_PATH_MAX + 1];  ///< Working path.
    char path2[FS_PATH_MAX + 1]; ///< Second path: rename, move.
    char name[FS_NAME_MAX + 1];  ///< A name received from the PC.
    uint8_t data[DATASET_MAX];   ///< Dataset in or out.
};

static struct mtp *mtp;

static const uint16_t operations[] = {
    OP_GET_DEVICE_INFO,
    OP_OPEN_SESSION,
    OP_CLOSE_SESSION,
    OP_GET_STORAGE_IDS,
    OP_GET_STORAGE_INFO,
    OP_GET_NUM_OBJECTS,
    OP_GET_OBJECT_HANDLES,
    OP_GET_OBJECT_INFO,
    OP_GET_OBJECT,
    OP_DELETE_OBJECT,
    OP_SEND_OBJECT_INFO,
    OP_SEND_OBJECT,
    OP_GET_DEVICE_PROP_DESC,
    OP_GET_DEVICE_PROP_VALUE,
    OP_MOVE_OBJECT,
    OP_GET_PARTIAL_OBJECT,
    OP_GET_OBJECT_PROPS_SUPPORTED,
    OP_GET_OBJECT_PROP_DESC,
    OP_GET_OBJECT_PROP_VALUE,
    OP_SET_OBJECT_PROP_VALUE,
    OP_SEND_PARTIAL_OBJECT,
    OP_GET_PARTIAL_OBJECT_64,
    OP_TRUNCATE_OBJECT,
    OP_BEGIN_EDIT_OBJECT,
    OP_END_EDIT_OBJECT,
};

static const uint16_t objectProps[] = {
    PROP_STORAGE_ID,
    PROP_OBJECT_FORMAT,
    PROP_PROTECTION_STATUS,
    PROP_OBJECT_SIZE,
    PROP_OBJECT_FILE_NAME,
    PROP_PARENT_OBJECT,
    PROP_PUOID,
    PROP_NAME,
};

/**
 * A file format by the extension of its name.
 */
struct extension {
    const char *ext; ///< Lower case, without the dot.
    uint16_t format; ///< enum format.
};

static const struct extension extensions[] = {
    { "txt", FORMAT_TEXT },  { "wav", FORMAT_WAV }, { "jpg", FORMAT_JPEG },
    { "jpeg", FORMAT_JPEG }, { "bmp", FORMAT_BMP }, { "png", FORMAT_PNG },
};

static const uint16_t deviceProps[] = {
    PROP_DEVICE_FRIENDLY_NAME,
};

static const uint16_t formats[] = {
    FORMAT_UNDEFINED, FORMAT_ASSOCIATION, FORMAT_TEXT, FORMAT_WAV,
    FORMAT_JPEG,      FORMAT_BMP,         FORMAT_PNG,
};

/*
 * Strings: a count of UTF-16 units including the NUL, then the units.
 */

/*
 * Next code point of a UTF-8 string; an invalid byte reads as U+FFFD.
 */
static uint32_t nextCodePoint(const char **str)
{
    const uint8_t *s = (const uint8_t *)*str;
    uint32_t cp = s[0];
    size_t len = 1;

    if (cp >= 0xF0) {
        cp &= 0x07;
        len = 4;
    } else if (cp >= 0xE0) {
        cp &= 0x0F;
        len = 3;
    } else if (cp >= 0xC0) {
        cp &= 0x1F;
        len = 2;
    } else if (cp >= 0x80) {
        cp = 0xFFFD;
    }

    for (size_t i = 1; i < len; i++) {
        if ((s[i] & 0xC0) != 0x80) {
            *str += i;
            return 0xFFFD;
        }
        cp = (cp << 6) | (s[i] & 0x3F);
    }

    *str += len;
    return cp;
}

/*
 * Write a string; one longer than the room or STRING_MAX is cut.
 */
static size_t putString(uint8_t *dst, const size_t room, const char *str)
{
    if ((str[0] == '\0') || (room < 5)) {
        dst[0] = 0;
        return 1;
    }

    size_t maxUnits = (room - 3) / 2;
    if (maxUnits > STRING_MAX - 1)
        maxUnits = STRING_MAX - 1;

    size_t units = 0;
    while ((*str != '\0') && (units < maxUnits)) {
        uint32_t cp = nextCodePoint(&str);
        if (cp >= 0x10000) {
            if (units + 2 > maxUnits)
                break;
            cp -= 0x10000;
            putLe16(&dst[1 + units * 2], 0xD800 | (cp >> 10));
            units++;
            cp = 0xDC00 | (cp & 0x3FF);
        }
        putLe16(&dst[1 + units * 2], cp);
        units++;
    }

    putLe16(&dst[1 + units * 2], 0);
    dst[0] = units + 1;
    return 1 + (units + 1) * 2;
}

static size_t putUtf8(char *out, const uint32_t cp)
{
    if (cp < 0x80) {
        out[0] = cp;
        return 1;
    }
    if (cp < 0x800) {
        out[0] = 0xC0 | (cp >> 6);
        out[1] = 0x80 | (cp & 0x3F);
        return 2;
    }
    if (cp < 0x10000) {
        out[0] = 0xE0 | (cp >> 12);
        out[1] = 0x80 | ((cp >> 6) & 0x3F);
        out[2] = 0x80 | (cp & 0x3F);
        return 3;
    }
    out[0] = 0xF0 | (cp >> 18);
    out[1] = 0x80 | ((cp >> 12) & 0x3F);
    out[2] = 0x80 | ((cp >> 6) & 0x3F);
    out[3] = 0x80 | (cp & 0x3F);
    return 4;
}

/*
 * Read a string into UTF-8.
 *
 * @return 0, or -EINVAL if it does not fit len bytes or is malformed.
 */
static int getString(const uint8_t *src, const size_t avail, char *out,
                     const size_t size)
{
    if (avail < 1)
        return -EINVAL;

    size_t units = src[0];
    if (avail < 1 + units * 2)
        return -EINVAL;

    size_t len = 0;
    for (size_t i = 0; i < units; i++) {
        uint32_t cp = getLe16(&src[1 + i * 2]);
        if (cp == 0)
            break;
        if ((cp >= 0xD800) && (cp < 0xDC00) && (i + 1 < units)) {
            uint32_t low = getLe16(&src[3 + i * 2]);
            if ((low < 0xDC00) || (low >= 0xE000))
                return -EINVAL;
            cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
            i++;
        } else if ((cp >= 0xD800) && (cp < 0xE000)) {
            return -EINVAL;
        }
        char utf8[4];
        size_t n = putUtf8(utf8, cp);
        if (len + n >= size)
            return -EINVAL;
        memcpy(&out[len], utf8, n);
        len += n;
    }

    out[len] = '\0';
    return 0;
}

/*
 * A name the PC may give a file or folder.
 */
static bool validName(const char *name, const uint32_t parent)
{
    if ((name[0] == '\0') || (strcmp(name, ".") == 0)
        || (strcmp(name, "..") == 0) || (strchr(name, '/') != NULL))
        return false;

    return (parent != 0) || (strcmp(name, UPLOAD_NAME) != 0);
}

/*
 * Object table.
 */

static struct object *lookup(const uint32_t handle)
{
    if ((handle == 0) || (handle > mtp->count))
        return NULL;

    return mtp->objects[handle - 1];
}

static bool isFolder(const uint32_t handle)
{
    const struct object *obj = lookup(handle);

    return (obj != NULL) && (obj->type == FS_TYPE_DIR);
}

static struct object *newObject(const uint32_t parent, const uint8_t type,
                                const char *name)
{
    struct object *obj = malloc(sizeof(*obj) + strlen(name) + 1);

    if (obj == NULL)
        return NULL;

    obj->parent = parent;
    obj->type = type;
    obj->seen = 1;
    obj->pending = 0;
    obj->_reserved = 0;
    strcpy(obj->name, name);
    return obj;
}

/*
 * @return the new object's handle, or 0 when the table is full.
 */
static uint32_t addObject(const uint32_t parent, const uint8_t type,
                          const char *name)
{
    if (mtp->count == mtp->capacity) {
        uint32_t capacity = (mtp->capacity == 0) ? TABLE_FIRST :
                                                   mtp->capacity * 2;
        if (capacity > MTP_MAX_OBJECTS)
            capacity = MTP_MAX_OBJECTS;
        if (capacity == mtp->count)
            return 0;

        struct object **grown = realloc(mtp->objects,
                                        capacity * sizeof(*grown));
        if (grown == NULL)
            return 0;
        mtp->objects = grown;
        mtp->capacity = capacity;
    }

    struct object *obj = newObject(parent, type, name);
    if (obj == NULL)
        return 0;

    mtp->objects[mtp->count] = obj;
    mtp->count++;
    return mtp->count;
}

static void dropObject(const uint32_t handle)
{
    free(mtp->objects[handle - 1]);
    mtp->objects[handle - 1] = NULL;
    if (mtp->pending == handle)
        mtp->pending = 0;
}

/*
 * Drop the objects whose folder was dropped, until none is left.
 */
static void dropOrphans(void)
{
    bool dropped = true;

    while (dropped) {
        dropped = false;
        for (uint32_t i = 0; i < mtp->count; i++) {
            const struct object *obj = mtp->objects[i];
            if ((obj != NULL) && (obj->parent != 0)
                && (lookup(obj->parent) == NULL)) {
                dropObject(i + 1);
                dropped = true;
            }
        }
    }
}

static void freeTable(void)
{
    for (uint32_t i = 0; i < mtp->count; i++)
        free(mtp->objects[i]);

    free(mtp->objects);
    mtp->objects = NULL;
    mtp->count = 0;
    mtp->capacity = 0;
    mtp->pending = 0;
}

/*
 * @return the handle of name in the folder, or 0.
 */
static uint32_t findChild(const uint32_t parent, const char *name)
{
    for (uint32_t i = 0; i < mtp->count; i++) {
        const struct object *obj = mtp->objects[i];
        if ((obj != NULL) && (obj->parent == parent)
            && (strcmp(obj->name, name) == 0))
            return i + 1;
    }

    return 0;
}

/*
 * Paths.
 */

/*
 * Path of an object, or "/" for the root (handle 0), built backwards from
 * the object up its folders.
 */
static int pathOf(const uint32_t handle, char *out)
{
    size_t len = 0;

    for (uint32_t h = handle; h != 0;) {
        const struct object *obj = lookup(h);
        if (obj == NULL)
            return -ENOENT;
        len += strlen(obj->name) + 1;
        h = obj->parent;
    }

    if (len > FS_PATH_MAX)
        return -ENAMETOOLONG;

    if (len == 0) {
        strcpy(out, "/");
        return 0;
    }

    out[len] = '\0';
    for (uint32_t h = handle; h != 0;) {
        const struct object *obj = lookup(h);
        size_t nameLen = strlen(obj->name);
        len -= nameLen;
        memcpy(&out[len], obj->name, nameLen);
        len--;
        out[len] = '/';
        h = obj->parent;
    }

    return 0;
}

static int joinPath(char *out, const uint32_t folder, const char *name)
{
    int ret = pathOf(folder, out);
    if (ret < 0)
        return ret;

    size_t len = strlen(out);
    if (len > 1)
        out[len++] = '/';

    if (len + strlen(name) > FS_PATH_MAX)
        return -ENAMETOOLONG;

    strcpy(&out[len], name);
    return 0;
}

static uint16_t responseOf(const int err)
{
    switch (err) {
        case 0:
            return RC_OK;
        case -ENOSPC:
            return RC_STORE_FULL;
        case -ENOENT:
            return RC_INVALID_OBJECT_HANDLE;
        case -ENODEV:
            return RC_STORE_NOT_AVAILABLE;
        case -EEXIST:
        case -ENOTEMPTY:
        case -EACCES:
        case -EROFS:
        case -EISDIR:
        case -ENOTDIR:
            return RC_ACCESS_DENIED;
        case -EINVAL:
        case -ENAMETOOLONG:
            return RC_INVALID_PARAMETER;
        default:
            return RC_GENERAL_ERROR;
    }
}

/*
 * Listing: bring the table in line with a folder of the volume. Names new
 * on the volume get handles, vanished ones lose theirs; an object sent with
 * SendObjectInfo and not yet written stays.
 */
static int syncFolder(const uint32_t folder)
{
    struct fsDir *dir;
    struct fsInfo info;

    for (uint32_t i = 0; i < mtp->count; i++) {
        struct object *obj = mtp->objects[i];
        if ((obj != NULL) && (obj->parent == folder))
            obj->seen = obj->pending;
    }

    int ret = pathOf(folder, mtp->path);
    if (ret == 0)
        ret = fs_dirOpen(&dir, mtp->path);
    if ((ret == -ENOENT) && (folder != 0)) {
        dropObject(folder); // Removed by the radio since
        dropOrphans();
    }
    if (ret < 0)
        return ret;

    while ((ret = fs_dirRead(dir, &info)) > 0) {
        if ((folder == 0) && (strcmp(info.name, UPLOAD_NAME) == 0))
            continue;

        uint32_t handle = findChild(folder, info.name);
        struct object *obj = lookup(handle);
        if ((obj != NULL) && (obj->type != info.type)) {
            dropObject(handle);
            obj = NULL;
        }

        if (obj != NULL) {
            obj->seen = 1;
        } else if (addObject(folder, info.type, info.name) == 0) {
            ret = -ENOMEM;
            break;
        }
    }
    fs_dirClose(dir);

    for (uint32_t i = 0; i < mtp->count; i++) {
        const struct object *obj = mtp->objects[i];
        if ((obj != NULL) && (obj->parent == folder) && (obj->seen == 0))
            dropObject(i + 1);
    }
    dropOrphans();

    return ret;
}

/*
 * The listing filter's folders: one, or every folder of the volume (the
 * table grows behind the index while it runs).
 */
static int syncListing(void)
{
    if (mtp->filterParent != ALL)
        return syncFolder(mtp->filterParent);

    int ret = syncFolder(0);
    for (uint32_t i = 0; (ret >= 0) && (i < mtp->count); i++) {
        if ((mtp->objects[i] != NULL) && (mtp->objects[i]->type == FS_TYPE_DIR))
            ret = syncFolder(i + 1);
        if (ret == -ENOENT)
            ret = 0; // That folder is gone, the rest is listed
    }

    return ret;
}

static uint16_t formatOf(const struct object *obj)
{
    if (obj->type == FS_TYPE_DIR)
        return FORMAT_ASSOCIATION;

    const char *dot = strrchr(obj->name, '.');
    if (dot == NULL)
        return FORMAT_UNDEFINED;

    for (size_t i = 0; i < ARRAY_SIZE(extensions); i++) {
        const char *ext = extensions[i].ext;
        size_t j = 0;
        while ((ext[j] != '\0') && ((dot[j + 1] | 0x20) == ext[j]))
            j++;
        if ((ext[j] == '\0') && (dot[j + 1] == '\0'))
            return extensions[i].format;
    }

    return FORMAT_UNDEFINED;
}

static bool matchesFilter(const uint32_t index)
{
    const struct object *obj = mtp->objects[index];

    if ((obj == NULL) || (obj->pending != 0))
        return false;
    if ((mtp->filterParent != ALL) && (obj->parent != mtp->filterParent))
        return false;

    return (mtp->filterFormat == 0) || (formatOf(obj) == mtp->filterFormat);
}

/*
 * 64-bit FNV-1a of a path, the low half of the persistent unique object
 * identifier.
 */
static uint64_t pathHash(const char *path)
{
    uint64_t hash = 0xCBF29CE484222325ull;

    while (*path != '\0') {
        hash ^= (uint8_t)*path++;
        hash *= 0x100000001B3ull;
    }

    return hash;
}

/*
 * Transaction plumbing.
 */

static void putHeader(uint8_t *dst, const uint32_t length, const uint16_t type)
{
    putLe32(&dst[0], length);
    putLe16(&dst[4], type);
    putLe16(&dst[6], mtp->code);
    putLe32(&dst[8], mtp->transaction);
}

static void putLe64(uint8_t *dst, const uint64_t value)
{
    putLe32(&dst[0], (uint32_t)value);
    putLe32(&dst[4], (uint32_t)(value >> 32));
}

static void respond(const uint16_t code)
{
    mtp->respCode = code;
    mtp->phase = MTP_PHASE_RESPONSE;
}

/*
 * Send data[] as the data container; the dataset starts at
 * data[HEADER_SIZE], dataLen bytes with the header.
 */
static void sendBuffer(void)
{
    putHeader(mtp->data, mtp->dataLen, CONTAINER_DATA);
    mtp->source = IN_BUFFER;
    mtp->prefix = mtp->dataLen;
    mtp->inTotal = mtp->dataLen;
    mtp->inDone = 0;
    mtp->phase = MTP_PHASE_DATA_IN;
}

/*
 * Receive the data container into sink; a failed operation still takes its
 * data phase, then answers code.
 */
static void receiveData(const uint8_t sink, const uint16_t code)
{
    mtp->sink = sink;
    mtp->respCode = code;
    mtp->outTotal = 0;
    mtp->outDone = 0;
    mtp->dataLen = 0;
    mtp->overflow = 0;
    mtp->phase = MTP_PHASE_DATA_OUT;
}

static size_t putArray16(uint8_t *dst, const uint16_t *values,
                         const size_t count)
{
    putLe32(dst, count);
    for (size_t i = 0; i < count; i++)
        putLe16(&dst[4 + i * 2], values[i]);

    return 4 + count * 2;
}

static void closeFile(void)
{
    if (mtp->file != NULL) {
        fs_close(mtp->file);
        mtp->file = NULL;
    }
}

/*
 * Close the file being edited, which makes its changes permanent: littlefs
 * cannot drop the changes of an open file.
 */
static int endEdit(void)
{
    int ret = 0;

    if (mtp->edit != NULL) {
        ret = fs_close(mtp->edit);
        mtp->edit = NULL;
    }
    mtp->editing = 0;

    return ret;
}

/*
 * Abandon the data phase: close the file, remove an unfinished upload with
 * its object.
 */
static void abandon(void)
{
    const bool uploading = (mtp->phase == MTP_PHASE_DATA_OUT)
                        && (mtp->sink == OUT_UPLOAD);

    closeFile();
    if (uploading) {
        fs_remove(UPLOAD_PATH);
        if (mtp->pending != 0)
            dropObject(mtp->pending);
    }

    mtp->phase = MTP_PHASE_COMMAND;
}

/*
 * Operations without data, or with data in.
 */

static void getDeviceInfo(void)
{
    const hwInfo_t *hw = platform_getHwInfo();
    char model[sizeof(hw->name) + 1];
    uint8_t *d = mtp->data;
    size_t pos = HEADER_SIZE;

    memcpy(model, hw->name, sizeof(hw->name));
    model[sizeof(hw->name)] = '\0';

    putLe16(&d[pos], 100);   // Standard version 1.00
    putLe32(&d[pos + 2], 6); // Vendor extension: Microsoft
    putLe16(&d[pos + 6], 100);
    pos += 8;
    pos += putString(&d[pos], DATASET_MAX - pos, VENDOR_EXTENSION);
    putLe16(&d[pos], 0); // Functional mode: standard
    pos += 2;
    pos += putArray16(&d[pos], operations, ARRAY_SIZE(operations));
    putLe32(&d[pos], 0); // No events
    pos += 4;
    pos += putArray16(&d[pos], deviceProps, ARRAY_SIZE(deviceProps));
    putLe32(&d[pos], 0); // No capture formats
    pos += 4;
    pos += putArray16(&d[pos], formats, ARRAY_SIZE(formats));
    pos += putString(&d[pos], DATASET_MAX - pos, "OpenRTX");
    pos += putString(&d[pos], DATASET_MAX - pos, model);
    pos += putString(&d[pos], DATASET_MAX - pos, GIT_VERSION);
    pos += putString(&d[pos], DATASET_MAX - pos, mtp->serial);

    mtp->dataLen = pos;
    sendBuffer();
}

static void openSession(void)
{
    if (mtp->session != 0) {
        mtp->respParams[0] = mtp->session;
        mtp->nResp = 1;
        respond(RC_SESSION_ALREADY_OPEN);
        return;
    }
    if (mtp->params[0] == 0) {
        respond(RC_INVALID_PARAMETER);
        return;
    }
    if (!fs_isMounted()) {
        respond(RC_STORE_NOT_AVAILABLE);
        return;
    }

    fs_remove(UPLOAD_PATH); // Left by an unplug during a copy
    mtp->session = mtp->params[0];
    respond(RC_OK);
}

static void closeSession(void)
{
    closeFile();
    endEdit();
    freeTable();
    mtp->session = 0;
    respond(RC_OK);
}

static void getStorageIds(void)
{
    putLe32(&mtp->data[HEADER_SIZE], 1);
    putLe32(&mtp->data[HEADER_SIZE + 4], STORAGE_ID);
    mtp->dataLen = HEADER_SIZE + 8;
    sendBuffer();
}

static void getStorageInfo(void)
{
    struct fsUsage usage;
    uint8_t *d = mtp->data;
    size_t pos = HEADER_SIZE;

    if (mtp->params[0] != STORAGE_ID) {
        respond(RC_INVALID_STORAGE_ID);
        return;
    }

    int ret = fs_usage(&usage);
    if (ret < 0) {
        respond(responseOf(ret));
        return;
    }

    uint64_t blockSize = usage.blockSize;
    putLe16(&d[pos], STORAGE_FIXED_RAM);
    putLe16(&d[pos + 2], STORAGE_HIERARCHICAL);
    putLe16(&d[pos + 4], STORAGE_READ_WRITE);
    putLe64(&d[pos + 6], blockSize * usage.blockCount);
    putLe64(&d[pos + 14], blockSize * (usage.blockCount - usage.blocksUsed));
    putLe32(&d[pos + 22], ALL); // Free space in objects: not limited
    pos += 26;
    pos += putString(&d[pos], DATASET_MAX - pos, "Flash");
    pos += putString(&d[pos], DATASET_MAX - pos, "");

    mtp->dataLen = pos;
    sendBuffer();
}

/*
 * Parameters of GetNumObjects and GetObjectHandles into the listing filter.
 *
 * @return RC_OK or the response refusing them.
 */
static uint16_t listingFilter(void)
{
    const uint32_t storage = mtp->params[0];
    const uint32_t parent = mtp->params[2];

    if ((storage != ALL) && (storage != STORAGE_ID))
        return RC_INVALID_STORAGE_ID;

    mtp->filterFormat = mtp->params[1];
    if (parent == 0)
        mtp->filterParent = ALL;
    else if (parent == ALL)
        mtp->filterParent = 0;
    else if (isFolder(parent))
        mtp->filterParent = parent;
    else
        return RC_INVALID_PARENT_OBJECT;

    int ret = syncListing();
    return (ret < 0) ? responseOf(ret) : RC_OK;
}

static uint32_t countListing(void)
{
    uint32_t count = 0;

    for (uint32_t i = 0; i < mtp->count; i++) {
        if (matchesFilter(i))
            count++;
    }

    return count;
}

static void getNumObjects(void)
{
    uint16_t rc = listingFilter();

    if (rc == RC_OK) {
        mtp->respParams[0] = countListing();
        mtp->nResp = 1;
    }
    respond(rc);
}

static void getObjectHandles(void)
{
    uint16_t rc = listingFilter();

    if (rc != RC_OK) {
        respond(rc);
        return;
    }

    uint32_t count = countListing();
    putLe32(&mtp->data[HEADER_SIZE], count);
    mtp->dataLen = HEADER_SIZE + 4;
    sendBuffer();
    putLe32(mtp->data, mtp->dataLen + count * 4);
    mtp->source = IN_HANDLES;
    mtp->inTotal = mtp->dataLen + count * 4;
    mtp->cursor = 0;
}

/*
 * The object of the first parameter and its path in mtp->path, with its
 * current size; an object gone from the volume loses its handle.
 */
static struct object *statObject(const uint32_t handle, struct fsInfo *info)
{
    struct object *obj = lookup(handle);

    if ((obj == NULL) || (obj->pending != 0)) {
        respond(RC_INVALID_OBJECT_HANDLE);
        return NULL;
    }

    int ret = pathOf(handle, mtp->path);
    if (ret == 0)
        ret = fs_stat(mtp->path, info);
    if (ret == -ENOENT) {
        dropObject(handle);
        dropOrphans();
    }
    if (ret < 0) {
        respond(responseOf(ret));
        return NULL;
    }

    return obj;
}

static void getObjectInfo(void)
{
    struct fsInfo info;
    const struct object *obj = statObject(mtp->params[0], &info);

    if (obj == NULL)
        return;

    uint8_t *d = &mtp->data[HEADER_SIZE];
    memset(d, 0, OI_FILENAME);
    putLe32(&d[0], STORAGE_ID);
    putLe16(&d[OI_FORMAT], formatOf(obj));
    putLe32(&d[OI_SIZE], info.size);
    putLe32(&d[38], obj->parent);
    if (obj->type == FS_TYPE_DIR)
        putLe16(&d[42], ASSOCIATION_FOLDER);

    size_t pos = HEADER_SIZE + OI_FILENAME;
    pos += putString(&mtp->data[pos], DATASET_MAX - pos, obj->name);
    mtp->data[pos++] = 0; // Capture date: littlefs keeps none
    mtp->data[pos++] = 0; // Modification date
    mtp->data[pos++] = 0; // Keywords

    mtp->dataLen = pos;
    sendBuffer();
}

/*
 * GetObject and GetPartialObject: the header, then length bytes of the
 * file from offset.
 */
static void getObject(const bool partial, const bool wide)
{
    struct fsInfo info;
    const struct object *obj = statObject(mtp->params[0], &info);

    if (obj == NULL)
        return;
    if (obj->type != FS_TYPE_FILE) {
        respond(RC_INVALID_OBJECT_HANDLE);
        return;
    }

    // GetPartialObject64: offset in two parameters, then the length
    const uint32_t max = mtp->params[wide ? 3 : 2];
    uint32_t offset = partial ? mtp->params[1] : 0;
    if (wide && (mtp->params[2] != 0))
        offset = info.size; // Past any file of the volume
    uint32_t length = info.size;
    if (partial) {
        length = (offset < info.size) ? (info.size - offset) : 0;
        if (max < length)
            length = max;
    }

    int ret = fs_open(&mtp->file, mtp->path, FS_O_READ);
    if (ret < 0) {
        mtp->file = NULL;
        respond(responseOf(ret));
        return;
    }
    if (offset > 0)
        ret = fs_seek(mtp->file, offset);
    if (ret < 0) {
        closeFile();
        respond(responseOf(ret));
        return;
    }

    mtp->dataLen = HEADER_SIZE;
    sendBuffer();
    putLe32(mtp->data, HEADER_SIZE + length);
    mtp->source = IN_FILE;
    mtp->inTotal = HEADER_SIZE + length;
    mtp->fileShort = 0;
    if (partial) {
        mtp->respParams[0] = length;
        mtp->nResp = 1;
    }
}

/*
 * Remove a folder and everything in it, without recursion: go down to the
 * first entry, remove a file or an empty folder, start again. mtp->path
 * holds the folder.
 */
static int removeTree(void)
{
    const size_t top = strlen(mtp->path);
    struct fsInfo info;

    for (;;) {
        struct fsDir *dir;
        int ret = fs_dirOpen(&dir, mtp->path);
        if (ret < 0)
            return ret;
        ret = fs_dirRead(dir, &info);
        fs_dirClose(dir);
        if (ret < 0)
            return ret;

        size_t len = strlen(mtp->path);
        if (ret == 0) {
            ret = fs_remove(mtp->path);
            if ((ret < 0) || (len == top))
                return ret;
            *strrchr(mtp->path, '/') = '\0';
            continue;
        }

        if (len + 1 + strlen(info.name) > FS_PATH_MAX)
            return -ENAMETOOLONG;
        mtp->path[len] = '/';
        strcpy(&mtp->path[len + 1], info.name);

        if (info.type == FS_TYPE_FILE) {
            ret = fs_remove(mtp->path);
            mtp->path[len] = '\0';
            if (ret < 0)
                return ret;
        }
    }
}

static void deleteObject(void)
{
    const uint32_t handle = mtp->params[0];
    struct fsInfo info;

    endEdit(); // A path under the edited file may change

    if (handle == ALL) {
        respond(RC_PARAMETER_NOT_SUPPORTED);
        return;
    }

    const struct object *obj = statObject(handle, &info);
    if (obj == NULL)
        return;

    int ret = (obj->type == FS_TYPE_DIR) ? removeTree() : fs_remove(mtp->path);
    if ((ret == 0) || (ret == -ENOENT)) {
        dropObject(handle);
        dropOrphans();
        ret = 0;
    }

    respond(responseOf(ret));
}

/*
 * True if folder is handle or lies inside it.
 */
static bool isInside(uint32_t folder, const uint32_t handle)
{
    while (folder != 0) {
        if (folder == handle)
            return true;
        folder = lookup(folder)->parent;
    }

    return false;
}

/*
 * Rename the object of mtp->path to mtp->path2 (folder, name), refusing to
 * replace anything.
 */
static int moveTo(const uint32_t handle, const uint32_t folder,
                  const char *name)
{
    struct fsInfo info;

    int ret = joinPath(mtp->path2, folder, name);
    if (ret < 0)
        return ret;
    if (fs_stat(mtp->path2, &info) == 0)
        return -EEXIST;

    ret = fs_rename(mtp->path, mtp->path2);
    if (ret < 0)
        return ret;

    uint32_t stale = findChild(folder, name);
    if (stale != 0)
        dropObject(stale);
    dropOrphans();

    struct object *obj = lookup(handle);
    if (strcmp(obj->name, name) != 0) {
        struct object *renamed = newObject(folder, obj->type, name);
        if (renamed == NULL) {
            dropObject(handle); // Shown again at the next listing
            dropOrphans();
            return 0;
        }
        free(obj);
        mtp->objects[handle - 1] = renamed;
        obj = renamed;
    }
    obj->parent = folder;

    return 0;
}

static void moveObject(void)
{
    const uint32_t handle = mtp->params[0];
    uint32_t folder = mtp->params[2];
    struct fsInfo info;

    endEdit();

    if ((mtp->params[1] != STORAGE_ID) && (mtp->params[1] != ALL)) {
        respond(RC_INVALID_STORAGE_ID);
        return;
    }
    if (folder == ALL)
        folder = 0;
    if ((folder != 0) && !isFolder(folder)) {
        respond(RC_INVALID_PARENT_OBJECT);
        return;
    }

    const struct object *obj = statObject(handle, &info);
    if (obj == NULL)
        return;
    if (isInside(folder, handle)) {
        respond(RC_INVALID_PARENT_OBJECT);
        return;
    }
    if (folder == obj->parent) {
        respond(RC_OK);
        return;
    }

    respond(responseOf(moveTo(handle, folder, obj->name)));
}

static void getDevicePropDesc(const bool valueOnly)
{
    const hwInfo_t *hw = platform_getHwInfo();
    char name[sizeof(hw->name) + 9];
    uint8_t *d = mtp->data;
    size_t pos = HEADER_SIZE;

    if (mtp->params[0] != PROP_DEVICE_FRIENDLY_NAME) {
        respond(RC_DEVICE_PROP_NOT_SUPPORTED);
        return;
    }

    memcpy(name, "OpenRTX ", 8);
    memcpy(&name[8], hw->name, sizeof(hw->name));
    name[sizeof(name) - 1] = '\0';

    if (!valueOnly) {
        putLe16(&d[pos], PROP_DEVICE_FRIENDLY_NAME);
        putLe16(&d[pos + 2], TYPE_STRING);
        d[pos + 4] = 0; // Get only
        pos += 5;
        // Factory default, then the current value
        pos += putString(&d[pos], DATASET_MAX - pos, name);
    }
    pos += putString(&d[pos], DATASET_MAX - pos, name);
    if (!valueOnly)
        d[pos++] = 0; // No form

    mtp->dataLen = pos;
    sendBuffer();
}

static void getObjectPropsSupported(void)
{
    mtp->dataLen = HEADER_SIZE
                 + putArray16(&mtp->data[HEADER_SIZE], objectProps,
                              ARRAY_SIZE(objectProps));
    sendBuffer();
}

static uint16_t propType(const uint16_t prop)
{
    switch (prop) {
        case PROP_STORAGE_ID:
        case PROP_PARENT_OBJECT:
            return TYPE_UINT32;
        case PROP_OBJECT_FORMAT:
        case PROP_PROTECTION_STATUS:
            return TYPE_UINT16;
        case PROP_OBJECT_SIZE:
            return TYPE_UINT64;
        case PROP_PUOID:
            return TYPE_UINT128;
        case PROP_OBJECT_FILE_NAME:
        case PROP_NAME:
            return TYPE_STRING;
        default:
            return 0;
    }
}

/*
 * Bytes of a value of an integer type, zero for a string.
 */
static size_t typeSize(const uint16_t type)
{
    switch (type) {
        case TYPE_UINT16:
            return 2;
        case TYPE_UINT32:
            return 4;
        case TYPE_UINT64:
            return 8;
        case TYPE_UINT128:
            return 16;
        default:
            return 0;
    }
}

static void getObjectPropDesc(void)
{
    const uint16_t prop = mtp->params[0];
    const uint16_t type = propType(prop);
    uint8_t *d = mtp->data;
    size_t pos = HEADER_SIZE;

    if (type == 0) {
        respond(RC_INVALID_OBJECT_PROP_CODE);
        return;
    }

    putLe16(&d[pos], prop);
    putLe16(&d[pos + 2], type);
    d[pos + 4] = (prop == PROP_OBJECT_FILE_NAME) ? 1 : 0; // Get/set
    pos += 5;

    size_t size = typeSize(type); // Factory default: zero, empty
    memset(&d[pos], 0, (size == 0) ? 1 : size);
    pos += (size == 0) ? 1 : size;

    putLe32(&d[pos], 0); // Group code
    d[pos + 4] = 0;      // No form
    pos += 5;

    mtp->dataLen = pos;
    sendBuffer();
}

static void getObjectPropValue(void)
{
    const uint32_t handle = mtp->params[0];
    const uint16_t prop = mtp->params[1];
    struct fsInfo info;
    uint8_t *d = &mtp->data[HEADER_SIZE];

    const struct object *obj = statObject(handle, &info);
    if (obj == NULL)
        return;

    const uint16_t type = propType(prop);
    if (type == 0) {
        respond(RC_INVALID_OBJECT_PROP_CODE);
        return;
    }

    size_t len = typeSize(type);
    memset(d, 0, len);
    switch (prop) {
        case PROP_STORAGE_ID:
            putLe32(d, STORAGE_ID);
            break;
        case PROP_OBJECT_FORMAT:
            putLe16(d, formatOf(obj));
            break;
        case PROP_OBJECT_SIZE:
            putLe64(d, info.size);
            break;
        case PROP_PARENT_OBJECT:
            putLe32(d, obj->parent);
            break;
        case PROP_PUOID:
            putLe64(d, pathHash(mtp->path));
            break;
        case PROP_OBJECT_FILE_NAME:
        case PROP_NAME:
            len = putString(d, DATASET_MAX - HEADER_SIZE, obj->name);
            break;
        default: // Protection status: none
            break;
    }

    mtp->dataLen = HEADER_SIZE + len;
    sendBuffer();
}

/*
 * Operations with data out: the command starts the phase, finish() runs
 * after the last byte.
 */

static uint16_t storageAndParent(uint32_t *folder)
{
    const uint32_t storage = mtp->params[0];
    uint32_t parent = mtp->params[1];

    if ((storage != 0) && (storage != ALL) && (storage != STORAGE_ID))
        return RC_INVALID_STORAGE_ID;

    if (parent == ALL)
        parent = 0;
    if ((parent != 0) && !isFolder(parent))
        return RC_INVALID_PARENT_OBJECT;

    *folder = parent;
    return RC_OK;
}

static void sendObjectInfo(void)
{
    uint32_t folder;

    receiveData(OUT_DATASET, storageAndParent(&folder));
}

/*
 * Free space check of a new file of size bytes.
 */
static uint16_t roomFor(const uint32_t size)
{
    struct fsUsage usage;

    if (size == ALL)
        return RC_OBJECT_TOO_LARGE;

    int ret = fs_usage(&usage);
    if (ret < 0)
        return responseOf(ret);

    uint64_t free = (uint64_t)usage.blockSize
                  * (usage.blockCount - usage.blocksUsed);
    return (size > free) ? RC_STORE_FULL : RC_OK;
}

static uint16_t makeFolder(const uint32_t folder, uint32_t *handle)
{
    uint32_t existing = findChild(folder, mtp->name);
    const struct object *obj = lookup(existing);

    if (obj != NULL) {
        *handle = existing;
        return (obj->type == FS_TYPE_DIR) ? RC_OK : RC_ACCESS_DENIED;
    }

    int ret = joinPath(mtp->path, folder, mtp->name);
    if (ret == 0)
        ret = fs_mkdir(mtp->path);
    if (ret < 0)
        return responseOf(ret);

    *handle = addObject(folder, FS_TYPE_DIR, mtp->name);
    return (*handle == 0) ? RC_GENERAL_ERROR : RC_OK;
}

static uint16_t reserveFile(const uint32_t folder, const uint32_t size,
                            uint32_t *handle)
{
    uint16_t rc = roomFor(size);
    if (rc != RC_OK)
        return rc;

    uint32_t existing = findChild(folder, mtp->name);
    if (existing != 0) {
        if (lookup(existing)->type == FS_TYPE_DIR)
            return RC_ACCESS_DENIED;
        dropObject(existing); // Replaced when SendObject completes
    }

    *handle = addObject(folder, FS_TYPE_FILE, mtp->name);
    if (*handle == 0)
        return RC_GENERAL_ERROR;

    lookup(*handle)->pending = 1;
    mtp->pending = *handle;
    return RC_OK;
}

static void finishSendObjectInfo(void)
{
    const uint8_t *d = mtp->data;
    uint32_t folder;
    uint32_t handle = 0;

    storageAndParent(&folder);
    if (mtp->overflow || (mtp->dataLen <= OI_FILENAME)
        || (getString(&d[OI_FILENAME], mtp->dataLen - OI_FILENAME, mtp->name,
                      sizeof(mtp->name))
            < 0)) {
        respond(RC_INVALID_DATASET);
        return;
    }
    if (!validName(mtp->name, folder)) {
        respond(RC_INVALID_PARAMETER);
        return;
    }

    if (mtp->pending != 0)
        dropObject(mtp->pending); // A second SendObjectInfo replaces it

    uint16_t rc;
    if (getLe16(&d[OI_FORMAT]) == FORMAT_ASSOCIATION)
        rc = makeFolder(folder, &handle);
    else
        rc = reserveFile(folder, getLe32(&d[OI_SIZE]), &handle);

    if (rc == RC_OK) {
        mtp->respParams[0] = STORAGE_ID;
        mtp->respParams[1] = folder;
        mtp->respParams[2] = handle;
        mtp->nResp = 3;
    }
    respond(rc);
}

static void sendObject(void)
{
    if (mtp->pending == 0) {
        receiveData(OUT_DISCARD, RC_NO_VALID_OBJECT_INFO);
        return;
    }

    const uint8_t flags = FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC;
    int ret = fs_open(&mtp->file, UPLOAD_PATH, flags);
    if (ret < 0) {
        mtp->file = NULL;
        receiveData(OUT_DISCARD, responseOf(ret));
        return;
    }

    receiveData(OUT_UPLOAD, RC_OK);
}

static void finishSendObject(void)
{
    int ret = fs_close(mtp->file);
    mtp->file = NULL;

    if (mtp->respCode != RC_OK) {
        fs_remove(UPLOAD_PATH);
        dropObject(mtp->pending);
        respond(mtp->respCode);
        return;
    }

    const uint32_t handle = mtp->pending;
    if (ret == 0)
        ret = pathOf(handle, mtp->path);
    if (ret == 0)
        ret = fs_rename(UPLOAD_PATH, mtp->path);

    if (ret < 0) {
        fs_remove(UPLOAD_PATH);
        dropObject(handle);
    } else {
        lookup(handle)->pending = 0;
        mtp->pending = 0;
    }

    respond(responseOf(ret));
}

static void setObjectPropValue(void)
{
    const uint32_t handle = mtp->params[0];
    const uint16_t prop = mtp->params[1];
    uint16_t rc = RC_OK;

    endEdit(); // A rename changes the path

    if (lookup(handle) == NULL)
        rc = RC_INVALID_OBJECT_HANDLE;
    else if (propType(prop) == 0)
        rc = RC_INVALID_OBJECT_PROP_CODE;
    else if (prop != PROP_OBJECT_FILE_NAME)
        rc = RC_ACCESS_DENIED;

    receiveData(OUT_DATASET, rc);
}

static void finishSetObjectPropValue(void)
{
    const uint32_t handle = mtp->params[0];
    struct fsInfo info;

    if (mtp->overflow
        || (getString(mtp->data, mtp->dataLen, mtp->name, sizeof(mtp->name))
            < 0)) {
        respond(RC_INVALID_OBJECT_PROP_VALUE);
        return;
    }

    const struct object *obj = statObject(handle, &info);
    if (obj == NULL)
        return;
    if (!validName(mtp->name, obj->parent)) {
        respond(RC_INVALID_OBJECT_PROP_VALUE);
        return;
    }
    if (strcmp(obj->name, mtp->name) == 0) {
        respond(RC_OK);
        return;
    }

    respond(responseOf(moveTo(handle, obj->parent, mtp->name)));
}

/*
 * Android edit extension. BeginEditObject opens the file, SendPartialObject
 * writes at an offset, TruncateObject sets the size, EndEditObject closes
 * it. One file at a time.
 */

static void beginEditObject(void)
{
    const uint32_t handle = mtp->params[0];
    struct fsInfo info;

    if (mtp->editing != 0) {
        respond((handle == mtp->editing) ? RC_OK : RC_DEVICE_BUSY);
        return;
    }

    const struct object *obj = statObject(handle, &info);
    if (obj == NULL)
        return;
    if (obj->type != FS_TYPE_FILE) {
        respond(RC_INVALID_OBJECT_HANDLE);
        return;
    }

    int ret = fs_open(&mtp->edit, mtp->path, FS_O_READ | FS_O_WRITE);
    if (ret < 0) {
        mtp->edit = NULL;
        respond(responseOf(ret));
        return;
    }

    mtp->editing = handle;
    respond(RC_OK);
}

/*
 * The edit's handle is params[0] and a 64-bit size or offset follows it;
 * the volume's files stay below 4 GiB.
 */
static uint16_t editTarget(uint32_t *value)
{
    if ((mtp->editing == 0) || (mtp->params[0] != mtp->editing))
        return RC_GENERAL_ERROR;
    if (mtp->params[2] != 0)
        return RC_INVALID_PARAMETER;

    *value = mtp->params[1];
    return RC_OK;
}

static void sendPartialObject(void)
{
    uint32_t offset;
    uint16_t rc = editTarget(&offset);

    const uint32_t size = mtp->params[3];
    if ((rc == RC_OK) && (size > UINT32_MAX - offset))
        rc = RC_INVALID_PARAMETER;
    if (rc == RC_OK)
        rc = roomFor(size);
    if (rc == RC_OK)
        rc = responseOf(fs_seek(mtp->edit, offset));

    receiveData((rc == RC_OK) ? OUT_EDIT : OUT_DISCARD, rc);
}

static void truncateObject(void)
{
    uint32_t size;
    uint16_t rc = editTarget(&size);

    if (rc == RC_OK)
        rc = responseOf(fs_truncate(mtp->edit, size));

    respond(rc);
}

static void finishDataOut(void)
{
    if (mtp->sink == OUT_UPLOAD) {
        finishSendObject();
        return;
    }
    if (mtp->respCode != RC_OK) {
        respond(mtp->respCode);
        return;
    }

    switch (mtp->code) {
        case OP_SEND_OBJECT_INFO:
            finishSendObjectInfo();
            break;
        case OP_SET_OBJECT_PROP_VALUE:
            finishSetObjectPropValue();
            break;
        default:
            respond(RC_OK);
            break;
    }
}

static void runOperation(void)
{
    switch (mtp->code) {
        case OP_GET_STORAGE_IDS:
            getStorageIds();
            break;
        case OP_GET_STORAGE_INFO:
            getStorageInfo();
            break;
        case OP_GET_NUM_OBJECTS:
            getNumObjects();
            break;
        case OP_GET_OBJECT_HANDLES:
            getObjectHandles();
            break;
        case OP_GET_OBJECT_INFO:
            getObjectInfo();
            break;
        case OP_GET_OBJECT:
            getObject(false, false);
            break;
        case OP_GET_PARTIAL_OBJECT:
            getObject(true, false);
            break;
        case OP_GET_PARTIAL_OBJECT_64:
            getObject(true, true);
            break;
        case OP_SEND_PARTIAL_OBJECT:
            sendPartialObject();
            break;
        case OP_TRUNCATE_OBJECT:
            truncateObject();
            break;
        case OP_BEGIN_EDIT_OBJECT:
            beginEditObject();
            break;
        case OP_END_EDIT_OBJECT:
            respond(((mtp->editing != 0) && (mtp->params[0] == mtp->editing)) ?
                        responseOf(endEdit()) :
                        RC_GENERAL_ERROR);
            break;
        case OP_DELETE_OBJECT:
            deleteObject();
            break;
        case OP_SEND_OBJECT_INFO:
            sendObjectInfo();
            break;
        case OP_SEND_OBJECT:
            sendObject();
            break;
        case OP_MOVE_OBJECT:
            moveObject();
            break;
        case OP_GET_DEVICE_PROP_DESC:
            getDevicePropDesc(false);
            break;
        case OP_GET_DEVICE_PROP_VALUE:
            getDevicePropDesc(true);
            break;
        case OP_GET_OBJECT_PROPS_SUPPORTED:
            getObjectPropsSupported();
            break;
        case OP_GET_OBJECT_PROP_DESC:
            getObjectPropDesc();
            break;
        case OP_GET_OBJECT_PROP_VALUE:
            getObjectPropValue();
            break;
        case OP_SET_OBJECT_PROP_VALUE:
            setObjectPropValue();
            break;
        default:
            respond(RC_OPERATION_NOT_SUPPORTED);
            break;
    }
}

/*
 * Public interface.
 */

int mtp_open(const char *serial)
{
    if (mtp != NULL)
        return -EBUSY;

    mtp = calloc(1, sizeof(*mtp));
    if (mtp == NULL)
        return -ENOMEM;

    strncpy(mtp->serial, serial, SERIAL_MAX);
    return 0;
}

void mtp_close(void)
{
    if (mtp == NULL)
        return;

    abandon();
    endEdit();
    freeTable();
    free(mtp);
    mtp = NULL;
}

int mtp_command(const uint8_t *buf, const size_t len)
{
    if ((len < HEADER_SIZE) || (getLe32(buf) != len)
        || (getLe16(&buf[4]) != CONTAINER_COMMAND)
        || (len > HEADER_SIZE + MAX_PARAMS * 4))
        return -EINVAL;

    abandon();
    mtp->code = getLe16(&buf[6]);
    mtp->transaction = getLe32(&buf[8]);
    memset(mtp->params, 0, sizeof(mtp->params));
    for (size_t i = 0; i < (len - HEADER_SIZE) / 4; i++)
        mtp->params[i] = getLe32(&buf[HEADER_SIZE + i * 4]);
    mtp->nResp = 0;
    mtp->respCode = RC_OK;

    if (mtp->code == OP_GET_DEVICE_INFO)
        getDeviceInfo();
    else if (mtp->code == OP_OPEN_SESSION)
        openSession();
    else if (mtp->session == 0)
        respond(RC_SESSION_NOT_OPEN);
    else if (mtp->code == OP_CLOSE_SESSION)
        closeSession();
    else
        runOperation();

    return 0;
}

enum mtpPhase mtp_phase(void)
{
    return mtp->phase;
}

/*
 * Bytes of the listing from offset on: each matching handle in turn.
 */
static size_t handleBytes(uint8_t *buf, const size_t len, uint32_t offset)
{
    for (size_t i = 0; i < len; i++, offset++) {
        if ((offset % 4) == 0) {
            while (!matchesFilter(mtp->cursor))
                mtp->cursor++;
            mtp->current = mtp->cursor + 1;
            mtp->cursor++;
        }
        buf[i] = mtp->current >> (8 * (offset % 4));
    }

    return len;
}

/*
 * Bytes of the file; past its end (it shrank meanwhile) zeros.
 */
static void fileBytes(uint8_t *buf, const size_t len)
{
    size_t got = 0;

    if (!mtp->fileShort) {
        int ret = fs_read(mtp->file, buf, len);
        got = (ret > 0) ? (size_t)ret : 0;
    }
    if (got < len) {
        mtp->fileShort = 1;
        memset(&buf[got], 0, len - got);
    }
}

size_t mtp_dataIn(uint8_t *buf, const size_t len)
{
    size_t done = 0;

    while ((done < len) && (mtp->inDone < mtp->inTotal)) {
        uint32_t left = mtp->inTotal - mtp->inDone;
        size_t n = len - done;
        if (n > left)
            n = left;

        if (mtp->inDone < mtp->prefix) {
            if (n > mtp->prefix - mtp->inDone)
                n = mtp->prefix - mtp->inDone;
            memcpy(&buf[done], &mtp->data[mtp->inDone], n);
        } else if (mtp->source == IN_FILE) {
            fileBytes(&buf[done], n);
        } else {
            handleBytes(&buf[done], n, mtp->inDone - mtp->prefix);
        }

        done += n;
        mtp->inDone += n;
    }

    if (mtp->inDone == mtp->inTotal) {
        closeFile();
        if (mtp->fileShort)
            mtp->respCode = RC_INCOMPLETE_TRANSFER;
        mtp->phase = MTP_PHASE_RESPONSE;
    }

    return done;
}

uint32_t mtp_dataLeft(void)
{
    if (mtp->outDone < HEADER_SIZE)
        return MTP_PACKET - mtp->outDone;

    return mtp->outTotal - mtp->outDone;
}

/*
 * The header is in: check it belongs to the command.
 */
static void checkHeader(void)
{
    const uint8_t *h = mtp->header;

    mtp->outTotal = getLe32(h);
    if ((getLe16(&h[4]) != CONTAINER_DATA) || (getLe16(&h[6]) != mtp->code)
        || (getLe32(&h[8]) != mtp->transaction)
        || (mtp->outTotal < HEADER_SIZE)) {
        if (mtp->outTotal < HEADER_SIZE)
            mtp->outTotal = HEADER_SIZE;
        if (mtp->respCode == RC_OK)
            mtp->respCode = RC_INVALID_TRANSACTION_ID;
    }
}

static void payload(const uint8_t *buf, const size_t len)
{
    if (mtp->respCode != RC_OK)
        return;

    if ((mtp->sink == OUT_UPLOAD) || (mtp->sink == OUT_EDIT)) {
        struct fsFile *file = (mtp->sink == OUT_EDIT) ? mtp->edit : mtp->file;
        int ret = fs_write(file, buf, len);
        if (ret < 0)
            mtp->respCode = responseOf(ret);
        return;
    }

    if (mtp->sink == OUT_DATASET) {
        size_t n = len;
        if (n > DATASET_MAX - mtp->dataLen) {
            n = DATASET_MAX - mtp->dataLen;
            mtp->overflow = 1;
        }
        memcpy(&mtp->data[mtp->dataLen], buf, n);
        mtp->dataLen += n;
    }
}

void mtp_dataOut(const uint8_t *buf, const size_t len)
{
    size_t used = 0;

    while ((used < len) && (mtp->outDone < HEADER_SIZE)) {
        mtp->header[mtp->outDone++] = buf[used++];
        if (mtp->outDone == HEADER_SIZE)
            checkHeader();
    }

    if (mtp->outDone >= HEADER_SIZE) {
        size_t n = len - used;
        if (n > mtp->outTotal - mtp->outDone)
            n = mtp->outTotal - mtp->outDone;
        payload(&buf[used], n);
        mtp->outDone += n;

        if (mtp->outDone == mtp->outTotal)
            finishDataOut();
    }
}

void mtp_dataOutEnd(void)
{
    if (mtp->phase != MTP_PHASE_DATA_OUT)
        return;

    mtp->respCode = RC_INCOMPLETE_TRANSFER;
    if (mtp->sink == OUT_UPLOAD)
        finishSendObject();
    else
        respond(RC_INCOMPLETE_TRANSFER);
}

size_t mtp_response(uint8_t *buf)
{
    const size_t len = HEADER_SIZE + mtp->nResp * 4;

    putHeader(buf, len, CONTAINER_RESPONSE);
    putLe16(&buf[6], mtp->respCode);
    for (size_t i = 0; i < mtp->nResp; i++)
        putLe32(&buf[HEADER_SIZE + i * 4], mtp->respParams[i]);

    mtp->phase = MTP_PHASE_COMMAND;
    return len;
}

void mtp_cancel(void)
{
    abandon();
}

void mtp_reset(void)
{
    abandon();
    endEdit();
    freeTable();
    mtp->session = 0;
}

bool mtp_sessionOpen(void)
{
    return mtp->session != 0;
}
