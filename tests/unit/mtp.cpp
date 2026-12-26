/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "core/fs.h"
#include "core/mtp.h"
#include "core/nvmem_access.h"
#include "interfaces/nvmem.h"

/*
 * The MTP responder on the Linux target's flash file system, driven the way
 * the USB driver drives it: a command, the data phase in pieces, the
 * response.
 */
static constexpr uint32_t STORAGE = 0x00010001;
static constexpr uint32_t ROOT = 0xFFFFFFFF;
static constexpr uint32_t VOLUME = 16 * 1024 * 1024;

enum Code : uint16_t {
    GET_DEVICE_INFO = 0x1001,
    OPEN_SESSION = 0x1002,
    CLOSE_SESSION = 0x1003,
    GET_STORAGE_IDS = 0x1004,
    GET_STORAGE_INFO = 0x1005,
    GET_NUM_OBJECTS = 0x1006,
    GET_OBJECT_HANDLES = 0x1007,
    GET_OBJECT_INFO = 0x1008,
    GET_OBJECT = 0x1009,
    DELETE_OBJECT = 0x100B,
    SEND_OBJECT_INFO = 0x100C,
    SEND_OBJECT = 0x100D,
    GET_DEVICE_PROP_DESC = 0x1014,
    GET_DEVICE_PROP_VALUE = 0x1015,
    MOVE_OBJECT = 0x1019,
    GET_PARTIAL_OBJECT = 0x101B,
    GET_OBJECT_PROPS_SUPPORTED = 0x9801,
    GET_OBJECT_PROP_DESC = 0x9802,
    GET_OBJECT_PROP_VALUE = 0x9803,
    SET_OBJECT_PROP_VALUE = 0x9804,
    SEND_PARTIAL_OBJECT = 0x95C1,
    GET_PARTIAL_OBJECT_64 = 0x95C2,
    TRUNCATE_OBJECT = 0x95C3,
    BEGIN_EDIT_OBJECT = 0x95C4,
    END_EDIT_OBJECT = 0x95C5,

    OK = 0x2001,
    GENERAL_ERROR = 0x2002,
    SESSION_NOT_OPEN = 0x2003,
    INVALID_TRANSACTION_ID = 0x2004,
    OPERATION_NOT_SUPPORTED = 0x2005,
    INCOMPLETE_TRANSFER = 0x2007,
    INVALID_STORAGE_ID = 0x2008,
    INVALID_OBJECT_HANDLE = 0x2009,
    DEVICE_BUSY = 0x2019,
    STORE_FULL = 0x200C,
    ACCESS_DENIED = 0x200F,
    NO_VALID_OBJECT_INFO = 0x2015,
    INVALID_PARENT_OBJECT = 0x201A,
    INVALID_PARAMETER = 0x201D,
    SESSION_ALREADY_OPEN = 0x201E,
    INVALID_OBJECT_PROP_CODE = 0xA801,

    FORMAT_UNDEFINED = 0x3000,
    FORMAT_ASSOCIATION = 0x3001,
    FORMAT_TEXT = 0x3004,

    PROP_OBJECT_SIZE = 0xDC04,
    PROP_OBJECT_FILE_NAME = 0xDC07,
    PROP_PARENT_OBJECT = 0xDC0B,
    PROP_PUOID = 0xDC41,
    PROP_FRIENDLY_NAME = 0xD402,
};

using Bytes = std::vector<uint8_t>;

struct Result {
    uint16_t code;
    std::vector<uint32_t> params;
    Bytes data; ///< The data in payload, without its header.
};

static uint32_t le32(const uint8_t *p)
{
    return p[0] | (p[1] << 8) | (p[2] << 16) | (uint32_t(p[3]) << 24);
}

static uint16_t le16(const uint8_t *p)
{
    return p[0] | (p[1] << 8);
}

static void put32(Bytes &b, uint32_t v)
{
    for (int i = 0; i < 4; i++)
        b.push_back(v >> (8 * i));
}

static void put16(Bytes &b, uint16_t v)
{
    b.push_back(v);
    b.push_back(v >> 8);
}

static Bytes container(uint16_t type, uint16_t code, uint32_t tid,
                       const Bytes &payload)
{
    Bytes c;

    put32(c, 12 + payload.size());
    put16(c, type);
    put16(c, code);
    put32(c, tid);
    c.insert(c.end(), payload.begin(), payload.end());
    return c;
}

/*
 * A string as UTF-16 units, NUL included.
 */
static void putString(Bytes &b, const std::vector<uint16_t> &units)
{
    if (units.empty()) {
        b.push_back(0);
        return;
    }
    b.push_back(units.size() + 1);
    for (uint16_t u : units)
        put16(b, u);
    put16(b, 0);
}

static std::vector<uint16_t> ascii(const char *s)
{
    std::vector<uint16_t> units;

    while (*s != '\0')
        units.push_back(uint8_t(*s++));
    return units;
}

static std::vector<uint16_t> readString(const Bytes &b, size_t pos)
{
    std::vector<uint16_t> units;
    size_t count = b.at(pos);

    for (size_t i = 0; (i + 1) < count; i++)
        units.push_back(le16(&b.at(pos + 1 + i * 2)));
    return units;
}

static uint32_t tid = 1;

/*
 * One transaction; data out sent in pieces of at most piece bytes, as
 * mtp_dataLeft() asks; data in taken in pieces of piece bytes. tidOut
 * overrides the data container's transaction ID.
 */
static Result run(uint16_t op, const std::vector<uint32_t> &params,
                  const Bytes *out = nullptr, size_t piece = 64,
                  uint32_t tidOut = 0)
{
    Bytes p;
    for (uint32_t v : params)
        put32(p, v);

    tid++;
    Bytes c = container(1, op, tid, p);
    REQUIRE(mtp_command(c.data(), c.size()) == 0);

    Result r;
    Bytes in;
    while (mtp_phase() == MTP_PHASE_DATA_IN) {
        Bytes buf(piece);
        size_t n = mtp_dataIn(buf.data(), piece);
        REQUIRE(n <= piece);
        in.insert(in.end(), buf.begin(), buf.begin() + n);
        if (n < piece)
            REQUIRE(mtp_phase() != MTP_PHASE_DATA_IN);
    }

    if (mtp_phase() == MTP_PHASE_DATA_OUT) {
        REQUIRE(out != nullptr);
        Bytes d = container(2, op, (tidOut != 0) ? tidOut : tid, *out);
        size_t pos = 0;
        while (mtp_phase() == MTP_PHASE_DATA_OUT) {
            size_t n = std::min<size_t>(mtp_dataLeft(), piece);
            n = std::min(n, d.size() - pos);
            REQUIRE(mtp_dataLeft() > 0);
            if (n == 0) {
                mtp_dataOutEnd();
                break;
            }
            mtp_dataOut(&d[pos], n);
            pos += n;
        }
    }

    REQUIRE(mtp_phase() == MTP_PHASE_RESPONSE);
    uint8_t resp[MTP_RESPONSE_MAX];
    size_t n = mtp_response(resp);
    REQUIRE(mtp_phase() == MTP_PHASE_COMMAND);
    REQUIRE(le32(resp) == n);
    REQUIRE(le16(&resp[4]) == 3);
    REQUIRE(le32(&resp[8]) == tid);
    r.code = le16(&resp[6]);
    for (size_t i = 12; i < n; i += 4)
        r.params.push_back(le32(&resp[i]));

    if (!in.empty()) {
        REQUIRE(in.size() >= 12);
        REQUIRE(le32(in.data()) == in.size());
        REQUIRE(le16(&in[4]) == 2);
        REQUIRE(le16(&in[6]) == op);
        REQUIRE(le32(&in[8]) == tid);
        r.data.assign(in.begin() + 12, in.end());
    }

    return r;
}

static void freshVolume()
{
    static bool opened = false;

    if (!opened) {
        char dir[] = "/tmp/mtp_test_XXXXXX";
        REQUIRE(mkdtemp(dir) != nullptr);
        setenv("XDG_STATE_HOME", dir, 1);
        nvm_init();
        opened = true;
    }
    if (fs_isMounted())
        REQUIRE(fs_unmount() == 0);
    REQUIRE(fs_format() == 0);
}

static void writeFile(const char *path, const Bytes &content)
{
    struct fsFile *f;

    REQUIRE(fs_open(&f, path, FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC) == 0);
    REQUIRE(fs_write(f, content.data(), content.size()) == int(content.size()));
    REQUIRE(fs_close(f) == 0);
}

static Bytes readFile(const char *path)
{
    struct fsFile *f;

    REQUIRE(fs_open(&f, path, FS_O_READ) == 0);
    Bytes b(fs_size(f));
    REQUIRE(fs_read(f, b.data(), b.size()) == int(b.size()));
    fs_close(f);
    return b;
}

static bool exists(const char *path)
{
    struct fsInfo info;

    return fs_stat(path, &info) == 0;
}

static Bytes pattern(size_t len)
{
    Bytes b(len);

    for (size_t i = 0; i < len; i++)
        b[i] = uint8_t(i * 7 + (i >> 8));
    return b;
}

/*
 * A fresh volume and an open session; closed at the end of the scope.
 */
struct Session {
    Session()
    {
        freshVolume();
        REQUIRE(mtp_open("0123456789ABCDEF01234567") == 0);
        REQUIRE(run(OPEN_SESSION, { 1 }).code == OK);
    }
    ~Session()
    {
        mtp_close();
    }
};

static std::vector<uint32_t> handles(uint32_t parent, uint32_t format = 0)
{
    Result r = run(GET_OBJECT_HANDLES, { STORAGE, format, parent });
    REQUIRE(r.code == OK);
    REQUIRE(r.data.size() >= 4);
    uint32_t count = le32(r.data.data());
    REQUIRE(r.data.size() == 4 + count * 4);

    std::vector<uint32_t> h;
    for (uint32_t i = 0; i < count; i++)
        h.push_back(le32(&r.data[4 + i * 4]));
    return h;
}

struct Info {
    uint16_t format;
    uint32_t size;
    uint32_t parent;
    std::vector<uint16_t> name;
};

static Info objectInfo(uint32_t handle)
{
    Result r = run(GET_OBJECT_INFO, { handle });
    REQUIRE(r.code == OK);
    REQUIRE(r.data.size() >= 56);
    return { le16(&r.data[4]), le32(&r.data[8]), le32(&r.data[38]),
             readString(r.data, 52) };
}

static uint32_t find(uint32_t parent, const char *name)
{
    for (uint32_t h : handles(parent)) {
        if (objectInfo(h).name == ascii(name))
            return h;
    }
    return 0;
}

static Bytes objectInfoDataset(uint16_t format, uint32_t size,
                               const std::vector<uint16_t> &name)
{
    Bytes d;

    put32(d, STORAGE);
    put16(d, format);
    put16(d, 0);
    put32(d, size);
    put16(d, 0);
    for (int i = 0; i < 6; i++)
        put32(d, 0);
    put32(d, 0); // Parent
    put16(d, (format == FORMAT_ASSOCIATION) ? 1 : 0);
    put32(d, 0);
    put32(d, 0);
    putString(d, name);
    putString(d, {});
    putString(d, {});
    putString(d, {});
    return d;
}

/*
 * SendObjectInfo then SendObject: the new handle.
 */
static uint32_t send(uint32_t parent, const char *name, const Bytes &content,
                     size_t piece = 64)
{
    Bytes info = objectInfoDataset(FORMAT_UNDEFINED, content.size(),
                                   ascii(name));
    Result r = run(SEND_OBJECT_INFO, { STORAGE, parent }, &info);
    REQUIRE(r.code == OK);
    REQUIRE(r.params.size() == 3);
    REQUIRE(run(SEND_OBJECT, {}, &content, piece).code == OK);
    return r.params[2];
}

TEST_CASE("MTP rejects what is not a command container", "[mtp]")
{
    freshVolume();
    REQUIRE(mtp_open("1") == 0);
    REQUIRE(mtp_open("1") == -EBUSY);

    Bytes c = container(1, GET_DEVICE_INFO, 1, {});
    REQUIRE(mtp_command(c.data(), 0) == -EINVAL);        // Zero-length packet
    REQUIRE(mtp_command(c.data(), 8) == -EINVAL);        // Short
    Bytes d = container(2, GET_DEVICE_INFO, 1, {});
    REQUIRE(mtp_command(d.data(), d.size()) == -EINVAL); // Data
    c.push_back(0);
    REQUIRE(mtp_command(c.data(), c.size()) == -EINVAL); // Bad length
    Bytes big = container(1, GET_DEVICE_INFO, 1, Bytes(24, 0));
    REQUIRE(mtp_command(big.data(), big.size()) == -EINVAL); // 6 params
    REQUIRE(mtp_phase() == MTP_PHASE_COMMAND);

    REQUIRE(run(0x1234, {}).code == SESSION_NOT_OPEN);
    REQUIRE(run(GET_STORAGE_IDS, {}).code == SESSION_NOT_OPEN);
    mtp_close();
}

TEST_CASE("MTP device info and sessions", "[mtp]")
{
    freshVolume();
    REQUIRE(mtp_open("0123456789ABCDEF01234567") == 0);

    Result r = run(GET_DEVICE_INFO, {}, nullptr, 7);
    REQUIRE(r.code == OK);
    REQUIRE(le16(&r.data[0]) == 100);
    REQUIRE(le32(&r.data[2]) == 6);
    static constexpr char VENDOR[] = "microsoft.com: 1.0; android.com: 1.0; ";
    REQUIRE(readString(r.data, 8) == ascii(VENDOR));
    size_t pos = 8 + 1 + sizeof(VENDOR) * 2 + 2;
    uint32_t ops = le32(&r.data[pos]);
    REQUIRE(ops == 25);
    pos += 4 + ops * 2;
    REQUIRE(le32(&r.data[pos]) == 0); // Events
    pos += 4;
    REQUIRE(le32(&r.data[pos]) == 1); // Device properties
    REQUIRE(le16(&r.data[pos + 4]) == PROP_FRIENDLY_NAME);
    pos += 6;
    REQUIRE(le32(&r.data[pos]) == 0); // Capture formats
    pos += 4;
    uint32_t formats = le32(&r.data[pos]);
    pos += 4 + formats * 2;
    REQUIRE(readString(r.data, pos) == ascii("OpenRTX"));
    for (int i = 0; i < 3; i++)
        pos += 1 + r.data[pos] * 2;
    REQUIRE(readString(r.data, pos) == ascii("0123456789ABCDEF01234567"));
    REQUIRE(pos + 1 + r.data[pos] * 2 == r.data.size());

    REQUIRE(run(OPEN_SESSION, { 0 }).code == INVALID_PARAMETER);
    REQUIRE(!mtp_sessionOpen());
    REQUIRE(run(OPEN_SESSION, { 5 }).code == OK);
    REQUIRE(mtp_sessionOpen());
    r = run(OPEN_SESSION, { 6 });
    REQUIRE(r.code == SESSION_ALREADY_OPEN);
    REQUIRE(r.params == std::vector<uint32_t>{ 5 });
    REQUIRE(run(CLOSE_SESSION, {}).code == OK);
    REQUIRE(!mtp_sessionOpen());
    REQUIRE(run(GET_STORAGE_IDS, {}).code == SESSION_NOT_OPEN);
    REQUIRE(run(OPEN_SESSION, { 8 }).code == OK);
    mtp_reset();
    REQUIRE(!mtp_sessionOpen());

    // No volume: no session
    REQUIRE(fs_unmount() == 0);
    REQUIRE(run(OPEN_SESSION, { 7 }).code == 0x2013);
    REQUIRE(fs_mount() == 0);
    mtp_close();
}

TEST_CASE("MTP storage", "[mtp]")
{
    Session s;

    Result r = run(GET_STORAGE_IDS, {});
    REQUIRE(r.code == OK);
    REQUIRE(r.data == Bytes{ 1, 0, 0, 0, 1, 0, 1, 0 });

    REQUIRE(run(GET_STORAGE_INFO, { 0x00020001 }).code == INVALID_STORAGE_ID);
    r = run(GET_STORAGE_INFO, { STORAGE });
    REQUIRE(r.code == OK);
    REQUIRE(le16(&r.data[0]) == 3);
    REQUIRE(le16(&r.data[2]) == 2);
    REQUIRE(le16(&r.data[4]) == 0);
    uint64_t capacity = le32(&r.data[6]) | (uint64_t(le32(&r.data[10])) << 32);
    uint64_t free = le32(&r.data[14]) | (uint64_t(le32(&r.data[18])) << 32);
    REQUIRE(capacity == VOLUME);
    REQUIRE(free > 0);
    REQUIRE(free < capacity);
    REQUIRE(readString(r.data, 26) == ascii("Flash"));

    REQUIRE(run(0x1234, {}).code == OPERATION_NOT_SUPPORTED);
}

TEST_CASE("MTP lists folders and all objects", "[mtp]")
{
    Session s;
    REQUIRE(fs_mkdir("/dir") == 0);
    REQUIRE(fs_mkdir("/dir/sub") == 0);
    writeFile("/a.txt", pattern(10));
    writeFile("/dir/b.bin", pattern(20));
    writeFile("/dir/sub/c", pattern(30));
    writeFile("/.mtp-upload", pattern(5)); // Left by an unplug

    REQUIRE(handles(ROOT).size() == 2);    // Never listed
    REQUIRE(exists("/.mtp-upload"));
    REQUIRE(run(CLOSE_SESSION, {}).code == OK);
    REQUIRE(run(OPEN_SESSION, { 2 }).code == OK);
    REQUIRE(!exists("/.mtp-upload"));

    std::vector<uint32_t> root = handles(ROOT);
    REQUIRE(root.size() == 2);
    uint32_t a = find(ROOT, "a.txt");
    uint32_t dir = find(ROOT, "dir");
    REQUIRE(a != 0);
    REQUIRE(dir != 0);

    Info ia = objectInfo(a);
    REQUIRE(ia.format == FORMAT_TEXT);
    REQUIRE(ia.size == 10);
    REQUIRE(ia.parent == 0);
    Info id = objectInfo(dir);
    REQUIRE(id.format == FORMAT_ASSOCIATION);

    REQUIRE(handles(dir).size() == 2);
    uint32_t sub = find(dir, "sub");
    REQUIRE(objectInfo(sub).parent == dir);

    // All objects, with and without a format, and counts
    REQUIRE(handles(0).size() == 5);
    REQUIRE(handles(0, FORMAT_ASSOCIATION).size() == 2);
    Result r = run(GET_NUM_OBJECTS, { ROOT, 0, 0 });
    REQUIRE(r.code == OK);
    REQUIRE(r.params == std::vector<uint32_t>{ 5 });
    REQUIRE(run(GET_NUM_OBJECTS, { 0x2, 0, 0 }).code == INVALID_STORAGE_ID);

    // A file is not a folder to list; a stale handle is invalid
    REQUIRE(run(GET_OBJECT_HANDLES, { STORAGE, 0, a }).code
            == INVALID_PARENT_OBJECT);
    REQUIRE(run(GET_OBJECT_INFO, { 999 }).code == INVALID_OBJECT_HANDLE);
}

TEST_CASE("MTP handles stay while the volume changes", "[mtp]")
{
    Session s;
    writeFile("/one", pattern(1));
    writeFile("/two", pattern(2));

    std::vector<uint32_t> first = handles(ROOT);
    REQUIRE(handles(ROOT) == first);
    uint32_t one = find(ROOT, "one");
    uint32_t two = find(ROOT, "two");

    // The radio adds and removes files during the session
    writeFile("/three", pattern(3));
    REQUIRE(fs_remove("/one") == 0);
    REQUIRE(run(GET_OBJECT_INFO, { one }).code == INVALID_OBJECT_HANDLE);

    std::vector<uint32_t> now = handles(ROOT);
    REQUIRE(now.size() == 2);
    REQUIRE(std::find(now.begin(), now.end(), two) != now.end());
    uint32_t three = find(ROOT, "three");
    REQUIRE(three > two);
    REQUIRE(three != one);

    // A file grows: the size is read again
    writeFile("/two", pattern(200));
    REQUIRE(objectInfo(two).size == 200);

    // A folder removed by the radio takes its contents' handles
    REQUIRE(fs_mkdir("/d") == 0);
    writeFile("/d/x", pattern(1));
    REQUIRE(handles(0).size() == 4);
    uint32_t d = find(ROOT, "d");
    uint32_t x = find(d, "x");
    REQUIRE(fs_remove("/d/x") == 0);
    REQUIRE(fs_remove("/d") == 0);
    REQUIRE(handles(0).size() == 2);
    REQUIRE(run(GET_OBJECT_INFO, { x }).code == INVALID_OBJECT_HANDLE);
}

TEST_CASE("MTP streams a file out", "[mtp]")
{
    Session s;
    const Bytes content = pattern(10000);
    writeFile("/big.bin", content);
    uint32_t h = find(ROOT, "big.bin");

    for (size_t piece : { 61, 64, 512, 2048 }) {
        Result r = run(GET_OBJECT, { h }, nullptr, piece);
        REQUIRE(r.code == OK);
        REQUIRE(r.data == content);
    }

    Result r = run(GET_PARTIAL_OBJECT, { h, 100, 500 }, nullptr, 33);
    REQUIRE(r.code == OK);
    REQUIRE(r.params == std::vector<uint32_t>{ 500 });
    REQUIRE(r.data == Bytes(content.begin() + 100, content.begin() + 600));

    r = run(GET_PARTIAL_OBJECT, { h, 9900, 500 });
    REQUIRE(r.code == OK);
    REQUIRE(r.data == Bytes(content.begin() + 9900, content.end()));

    r = run(GET_PARTIAL_OBJECT, { h, 20000, 500 });
    REQUIRE(r.code == OK);
    REQUIRE(r.data.empty());

    uint32_t dir;
    REQUIRE(fs_mkdir("/f") == 0);
    dir = find(ROOT, "f");
    REQUIRE(run(GET_OBJECT, { dir }).code == INVALID_OBJECT_HANDLE);

    // A new command abandons a read half done
    REQUIRE(run(GET_STORAGE_IDS, {}).code == OK);
    tid++;
    Bytes p;
    put32(p, h);
    Bytes c = container(1, GET_OBJECT, tid, p);
    REQUIRE(mtp_command(c.data(), c.size()) == 0);
    uint8_t buf[64];
    REQUIRE(mtp_dataIn(buf, sizeof(buf)) == sizeof(buf));
    mtp_cancel();
    REQUIRE(mtp_phase() == MTP_PHASE_COMMAND);
    REQUIRE(run(GET_OBJECT, { h }).data == content);
}

TEST_CASE("MTP receives a file and renames it at the end", "[mtp]")
{
    Session s;
    const Bytes content = pattern(5000);

    uint32_t h = send(ROOT, "new.bin", content, 37);
    REQUIRE(readFile("/new.bin") == content);
    REQUIRE(!exists("/.mtp-upload"));
    REQUIRE(find(ROOT, "new.bin") == h);
    REQUIRE(objectInfo(h).size == 5000);

    // Into a folder, replacing a file there
    REQUIRE(fs_mkdir("/cps") == 0);
    writeFile("/cps/codeplug.rtxc", pattern(10));
    uint32_t cps = find(ROOT, "cps");
    uint32_t old = find(cps, "codeplug.rtxc");
    uint32_t h2 = send(cps, "codeplug.rtxc", content, 512);
    REQUIRE(h2 != old);
    REQUIRE(readFile("/cps/codeplug.rtxc") == content);
    REQUIRE(handles(cps) == std::vector<uint32_t>{ h2 });
    REQUIRE(run(GET_OBJECT_INFO, { old }).code == INVALID_OBJECT_HANDLE);

    // Empty file
    uint32_t e = send(ROOT, "empty", {});
    REQUIRE(objectInfo(e).size == 0);
    REQUIRE(readFile("/empty").empty());

    // Not yet sent: not listed
    Bytes info = objectInfoDataset(FORMAT_UNDEFINED, 3, ascii("later"));
    REQUIRE(run(SEND_OBJECT_INFO, { STORAGE, ROOT }, &info).code == OK);
    REQUIRE(find(ROOT, "later") == 0);
    REQUIRE(handles(ROOT).size() == 3);
    Bytes three = { 1, 2, 3 };
    REQUIRE(run(SEND_OBJECT, {}, &three).code == OK);
    REQUIRE(readFile("/later") == three);
    REQUIRE(handles(ROOT).size() == 4);
}

TEST_CASE("MTP keeps the old file when a copy is cut", "[mtp]")
{
    Session s;
    const Bytes old = pattern(100);
    writeFile("/keep.bin", old);
    uint32_t keep = find(ROOT, "keep.bin");

    // Cancel during SendObject
    Bytes info = objectInfoDataset(FORMAT_UNDEFINED, 4000, ascii("keep.bin"));
    REQUIRE(run(SEND_OBJECT_INFO, { STORAGE, ROOT }, &info).code == OK);
    tid++;
    Bytes c = container(1, SEND_OBJECT, tid, {});
    REQUIRE(mtp_command(c.data(), c.size()) == 0);
    Bytes d = container(2, SEND_OBJECT, tid, pattern(4000));
    mtp_dataOut(d.data(), 64);
    mtp_dataOut(&d[64], 1000);
    REQUIRE(exists("/.mtp-upload"));
    mtp_cancel();
    REQUIRE(!exists("/.mtp-upload"));
    REQUIRE(readFile("/keep.bin") == old);
    REQUIRE(run(SEND_OBJECT, {}, &old).code == NO_VALID_OBJECT_INFO);

    // The file is listed again, under a new handle
    uint32_t again = find(ROOT, "keep.bin");
    REQUIRE(again != 0);
    REQUIRE(again != keep);

    // Short packet before the end
    REQUIRE(run(SEND_OBJECT_INFO, { STORAGE, ROOT }, &info).code == OK);
    tid++;
    c = container(1, SEND_OBJECT, tid, {});
    REQUIRE(mtp_command(c.data(), c.size()) == 0);
    mtp_dataOut(d.data(), 64);
    mtp_dataOutEnd();
    REQUIRE(mtp_phase() == MTP_PHASE_RESPONSE);
    uint8_t resp[MTP_RESPONSE_MAX];
    mtp_response(resp);
    REQUIRE(le16(&resp[6]) == INCOMPLETE_TRANSFER);
    REQUIRE(!exists("/.mtp-upload"));
    REQUIRE(readFile("/keep.bin") == old);

    // Unplug: the state is closed mid-copy
    REQUIRE(run(SEND_OBJECT_INFO, { STORAGE, ROOT }, &info).code == OK);
    tid++;
    c = container(1, SEND_OBJECT, tid, {});
    REQUIRE(mtp_command(c.data(), c.size()) == 0);
    mtp_dataOut(d.data(), 64);
    mtp_close();
    REQUIRE(readFile("/keep.bin") == old);
    REQUIRE(mtp_open("1") == 0);
    REQUIRE(run(OPEN_SESSION, { 1 }).code == OK);
    REQUIRE(!exists("/.mtp-upload"));
}

TEST_CASE("MTP refuses uploads it cannot take", "[mtp]")
{
    Session s;

    Bytes huge = objectInfoDataset(FORMAT_UNDEFINED, VOLUME, ascii("huge"));
    REQUIRE(run(SEND_OBJECT_INFO, { STORAGE, ROOT }, &huge).code == STORE_FULL);
    Bytes over = objectInfoDataset(FORMAT_UNDEFINED, 0xFFFFFFFF, ascii("x"));
    REQUIRE(run(SEND_OBJECT_INFO, { STORAGE, ROOT }, &over).code == 0xA809);

    Bytes data = pattern(300);
    REQUIRE(run(SEND_OBJECT, {}, &data).code == NO_VALID_OBJECT_INFO);

    for (const char *bad : { "", ".", "..", "a/b", ".mtp-upload" }) {
        Bytes info = objectInfoDataset(FORMAT_UNDEFINED, 1, ascii(bad));
        REQUIRE(run(SEND_OBJECT_INFO, { STORAGE, ROOT }, &info).code
                == INVALID_PARAMETER);
    }
    std::vector<uint16_t> longName(64, 'n');
    Bytes info = objectInfoDataset(FORMAT_UNDEFINED, 1, longName);
    REQUIRE(run(SEND_OBJECT_INFO, { STORAGE, ROOT }, &info).code == 0xA806);
    longName.pop_back();
    info = objectInfoDataset(FORMAT_UNDEFINED, 1, longName);
    REQUIRE(run(SEND_OBJECT_INFO, { STORAGE, ROOT }, &info).code == OK);

    info = objectInfoDataset(FORMAT_UNDEFINED, 1, ascii("y"));
    REQUIRE(run(SEND_OBJECT_INFO, { 0x00020001, ROOT }, &info).code
            == INVALID_STORAGE_ID);
    REQUIRE(run(SEND_OBJECT_INFO, { STORAGE, 777 }, &info).code
            == INVALID_PARENT_OBJECT);

    // The data container of another transaction
    Result r = run(SEND_OBJECT_INFO, { STORAGE, ROOT }, &info, 64, 12345);
    REQUIRE(r.code == INVALID_TRANSACTION_ID);
}

TEST_CASE("MTP edits a file in place (Android extension)", "[mtp]")
{
    Session s;
    const Bytes old = pattern(1000);
    writeFile("/edit.txt", old);
    writeFile("/other.txt", pattern(10));
    uint32_t h = find(ROOT, "edit.txt");
    uint32_t other = find(ROOT, "other.txt");

    // Not without BeginEditObject
    const Bytes patch = { 'a', 'b', 'c' };
    REQUIRE(run(SEND_PARTIAL_OBJECT, { h, 10, 0, 3 }, &patch).code
            == GENERAL_ERROR);
    REQUIRE(run(TRUNCATE_OBJECT, { h, 5, 0 }).code == GENERAL_ERROR);
    REQUIRE(run(END_EDIT_OBJECT, { h }).code == GENERAL_ERROR);
    REQUIRE(readFile("/edit.txt") == old);

    // Write in the middle and past the end, in pieces
    REQUIRE(run(BEGIN_EDIT_OBJECT, { h }).code == OK);
    REQUIRE(run(BEGIN_EDIT_OBJECT, { other }).code == DEVICE_BUSY);
    REQUIRE(run(SEND_PARTIAL_OBJECT, { h, 10, 0, 3 }, &patch, 5).code == OK);
    const Bytes tail = pattern(600);
    REQUIRE(run(SEND_PARTIAL_OBJECT, { h, 900, 0, 600 }, &tail, 64).code
            == OK);
    REQUIRE(run(SEND_PARTIAL_OBJECT, { h, 0, 1, 3 }, &patch).code
            == INVALID_PARAMETER);
    REQUIRE(run(END_EDIT_OBJECT, { h }).code == OK);

    Bytes want = old;
    std::copy(patch.begin(), patch.end(), want.begin() + 10);
    want.resize(900);
    want.insert(want.end(), tail.begin(), tail.end());
    REQUIRE(readFile("/edit.txt") == want);
    REQUIRE(objectInfo(h).size == 1500);

    // Truncate, the way a replace starts
    REQUIRE(run(BEGIN_EDIT_OBJECT, { h }).code == OK);
    REQUIRE(run(TRUNCATE_OBJECT, { h, 0, 1 }).code == INVALID_PARAMETER);
    REQUIRE(run(TRUNCATE_OBJECT, { h, 0, 0 }).code == OK);
    REQUIRE(run(SEND_PARTIAL_OBJECT, { h, 0, 0, 3 }, &patch).code == OK);
    REQUIRE(run(END_EDIT_OBJECT, { h }).code == OK);
    REQUIRE(readFile("/edit.txt") == patch);

    // GetPartialObject64
    Result r = run(GET_PARTIAL_OBJECT_64, { h, 1, 0, 10 });
    REQUIRE(r.code == OK);
    REQUIRE(r.params == std::vector<uint32_t>{ 2 });
    REQUIRE(r.data == Bytes(patch.begin() + 1, patch.end()));
    r = run(GET_PARTIAL_OBJECT_64, { h, 1, 1, 10 });
    REQUIRE(r.code == OK);
    REQUIRE(r.data.empty());

    // A folder cannot be edited; a delete ends the edit
    REQUIRE(fs_mkdir("/d") == 0);
    REQUIRE(run(BEGIN_EDIT_OBJECT, { find(ROOT, "d") }).code
            == INVALID_OBJECT_HANDLE);
    REQUIRE(run(BEGIN_EDIT_OBJECT, { h }).code == OK);
    REQUIRE(run(DELETE_OBJECT, { h }).code == OK);
    REQUIRE(!exists("/edit.txt"));
    REQUIRE(run(BEGIN_EDIT_OBJECT, { other }).code == OK);

    // Unplug during an edit keeps what was written
    REQUIRE(run(SEND_PARTIAL_OBJECT, { other, 0, 0, 3 }, &patch).code == OK);
    mtp_close();
    Bytes want2 = pattern(10);
    std::copy(patch.begin(), patch.end(), want2.begin());
    REQUIRE(readFile("/other.txt") == want2);
    REQUIRE(mtp_open("1") == 0);
    REQUIRE(run(OPEN_SESSION, { 1 }).code == OK);
}

TEST_CASE("MTP makes and deletes folders", "[mtp]")
{
    Session s;

    Bytes info = objectInfoDataset(FORMAT_ASSOCIATION, 0, ascii("pics"));
    Result r = run(SEND_OBJECT_INFO, { STORAGE, ROOT }, &info);
    REQUIRE(r.code == OK);
    REQUIRE(r.params[0] == STORAGE);
    REQUIRE(r.params[1] == 0);
    uint32_t pics = r.params[2];
    struct fsInfo st;
    REQUIRE(fs_stat("/pics", &st) == 0);
    REQUIRE(st.type == FS_TYPE_DIR);
    REQUIRE(objectInfo(pics).format == FORMAT_ASSOCIATION);

    // The same folder again: the same handle
    r = run(SEND_OBJECT_INFO, { 0, 0 }, &info);
    REQUIRE(r.code == OK);
    REQUIRE(r.params[2] == pics);

    info = objectInfoDataset(FORMAT_ASSOCIATION, 0, ascii("deep"));
    r = run(SEND_OBJECT_INFO, { STORAGE, pics }, &info);
    REQUIRE(r.code == OK);
    REQUIRE(r.params[1] == pics);
    uint32_t deep = r.params[2];
    uint32_t f1 = send(pics, "1.bmp", pattern(700));
    uint32_t f2 = send(deep, "2.png", pattern(70));
    REQUIRE(objectInfo(f1).format == 0x3804);
    REQUIRE(objectInfo(f2).format == 0x380B);
    writeFile("/pics/deep/3", pattern(3));

    REQUIRE(run(DELETE_OBJECT, { 0xFFFFFFFF }).code == 0x2006);
    REQUIRE(run(DELETE_OBJECT, { f1 }).code == OK);
    REQUIRE(!exists("/pics/1.bmp"));
    REQUIRE(run(DELETE_OBJECT, { f1 }).code == INVALID_OBJECT_HANDLE);

    REQUIRE(run(DELETE_OBJECT, { pics }).code == OK);
    REQUIRE(!exists("/pics"));
    REQUIRE(run(GET_OBJECT_INFO, { deep }).code == INVALID_OBJECT_HANDLE);
    REQUIRE(run(GET_OBJECT_INFO, { f2 }).code == INVALID_OBJECT_HANDLE);
    REQUIRE(handles(0).empty());
}

TEST_CASE("MTP renames and moves", "[mtp]")
{
    Session s;
    writeFile("/a.txt", pattern(5));
    writeFile("/b.txt", pattern(6));
    REQUIRE(fs_mkdir("/dir") == 0);
    uint32_t a = find(ROOT, "a.txt");
    uint32_t dir = find(ROOT, "dir");

    Bytes name;
    putString(name, ascii("c.txt"));
    REQUIRE(run(SET_OBJECT_PROP_VALUE, { a, PROP_OBJECT_FILE_NAME }, &name).code
            == OK);
    REQUIRE(!exists("/a.txt"));
    REQUIRE(readFile("/c.txt") == pattern(5));
    REQUIRE(objectInfo(a).name == ascii("c.txt"));
    REQUIRE(find(ROOT, "c.txt") == a);

    // Onto an existing name: refused, nothing replaced
    Bytes taken;
    putString(taken, ascii("b.txt"));
    REQUIRE(
        run(SET_OBJECT_PROP_VALUE, { a, PROP_OBJECT_FILE_NAME }, &taken).code
        == ACCESS_DENIED);
    REQUIRE(readFile("/b.txt") == pattern(6));

    // Read-only and unknown properties
    Bytes size(8, 0);
    REQUIRE(run(SET_OBJECT_PROP_VALUE, { a, PROP_OBJECT_SIZE }, &size).code
            == ACCESS_DENIED);
    REQUIRE(run(SET_OBJECT_PROP_VALUE, { a, 0xDCFF }, &size).code
            == INVALID_OBJECT_PROP_CODE);

    // Move into a folder and back, keeping the handle
    REQUIRE(run(MOVE_OBJECT, { a, STORAGE, dir }).code == OK);
    REQUIRE(readFile("/dir/c.txt") == pattern(5));
    REQUIRE(objectInfo(a).parent == dir);
    REQUIRE(handles(dir) == std::vector<uint32_t>{ a });
    REQUIRE(run(MOVE_OBJECT, { a, STORAGE, ROOT }).code == OK);
    REQUIRE(exists("/c.txt"));
    REQUIRE(run(MOVE_OBJECT, { a, STORAGE, 0 }).code == OK); // Already there
    REQUIRE(run(MOVE_OBJECT, { dir, STORAGE, dir }).code
            == INVALID_PARENT_OBJECT);
    REQUIRE(run(MOVE_OBJECT, { a, STORAGE, a }).code == INVALID_PARENT_OBJECT);

    // A folder renamed keeps its contents
    writeFile("/dir/in", pattern(1));
    uint32_t in = find(dir, "in");
    Bytes renamed;
    putString(renamed, ascii("folder"));
    REQUIRE(
        run(SET_OBJECT_PROP_VALUE, { dir, PROP_OBJECT_FILE_NAME }, &renamed).code
        == OK);
    REQUIRE(exists("/folder/in"));
    REQUIRE(run(GET_OBJECT, { in }).data == pattern(1));
}

TEST_CASE("MTP object properties", "[mtp]")
{
    Session s;
    writeFile("/p.txt", pattern(1234));
    uint32_t p = find(ROOT, "p.txt");

    Result r = run(GET_OBJECT_PROPS_SUPPORTED, { FORMAT_UNDEFINED });
    REQUIRE(r.code == OK);
    REQUIRE(le32(r.data.data()) == 8);

    r = run(GET_OBJECT_PROP_DESC, { PROP_OBJECT_FILE_NAME, FORMAT_TEXT });
    REQUIRE(r.code == OK);
    REQUIRE(r.data == Bytes{ 0x07, 0xDC, 0xFF, 0xFF, 1, 0, 0, 0, 0, 0, 0 });
    r = run(GET_OBJECT_PROP_DESC, { PROP_OBJECT_SIZE, FORMAT_TEXT });
    REQUIRE(r.code == OK);
    REQUIRE(r.data.size() == 5 + 8 + 5);
    REQUIRE(r.data[4] == 0);
    REQUIRE(run(GET_OBJECT_PROP_DESC, { 0xDCFF, 0 }).code
            == INVALID_OBJECT_PROP_CODE);

    r = run(GET_OBJECT_PROP_VALUE, { p, PROP_OBJECT_SIZE });
    REQUIRE(r.data == Bytes{ 0xD2, 0x04, 0, 0, 0, 0, 0, 0 });
    r = run(GET_OBJECT_PROP_VALUE, { p, PROP_PARENT_OBJECT });
    REQUIRE(r.data == Bytes{ 0, 0, 0, 0 });
    r = run(GET_OBJECT_PROP_VALUE, { p, PROP_OBJECT_FILE_NAME });
    REQUIRE(readString(r.data, 0) == ascii("p.txt"));
    r = run(GET_OBJECT_PROP_VALUE, { p, 0xDC44 });
    REQUIRE(readString(r.data, 0) == ascii("p.txt"));
    r = run(GET_OBJECT_PROP_VALUE, { p, PROP_PUOID });
    REQUIRE(r.data.size() == 16);
    Bytes puoid = r.data;
    REQUIRE(puoid != Bytes(16, 0));

    // The same path, another session: the same identifier
    REQUIRE(run(CLOSE_SESSION, {}).code == OK);
    REQUIRE(run(OPEN_SESSION, { 3 }).code == OK);
    p = find(ROOT, "p.txt");
    REQUIRE(run(GET_OBJECT_PROP_VALUE, { p, PROP_PUOID }).data == puoid);
    REQUIRE(run(GET_OBJECT_PROP_VALUE, { p, 0xDCFF }).code
            == INVALID_OBJECT_PROP_CODE);
    REQUIRE(run(GET_OBJECT_PROP_VALUE, { 99, PROP_OBJECT_SIZE }).code
            == INVALID_OBJECT_HANDLE);

    r = run(GET_DEVICE_PROP_DESC, { PROP_FRIENDLY_NAME });
    REQUIRE(r.code == OK);
    REQUIRE(le16(&r.data[0]) == PROP_FRIENDLY_NAME);
    REQUIRE(le16(&r.data[2]) == 0xFFFF);
    r = run(GET_DEVICE_PROP_VALUE, { PROP_FRIENDLY_NAME });
    REQUIRE(r.code == OK);
    std::vector<uint16_t> friendly = readString(r.data, 0);
    REQUIRE(friendly.size() > 8);
    REQUIRE(std::vector<uint16_t>(friendly.begin(), friendly.begin() + 8)
            == ascii("OpenRTX "));
    REQUIRE(run(GET_DEVICE_PROP_VALUE, { 0x5001 }).code == 0x200A);
}

TEST_CASE("MTP converts names between UTF-8 and UTF-16", "[mtp]")
{
    Session s;
    // "é" and U+1F4FB (radio) in UTF-8
    writeFile("/caf\xC3\xA9 \xF0\x9F\x93\xBB.txt", pattern(1));
    uint32_t h = handles(ROOT).at(0);
    std::vector<uint16_t> expected = { 'c',    'a', 'f', 0xE9, ' ', 0xD83D,
                                       0xDCFB, '.', 't', 'x',  't' };
    REQUIRE(objectInfo(h).name == expected);

    // Back from the PC: a rename with a surrogate pair
    Bytes name;
    putString(name, { 0x20AC, 0xD83D, 0xDE00 });
    REQUIRE(run(SET_OBJECT_PROP_VALUE, { h, PROP_OBJECT_FILE_NAME }, &name).code
            == OK);
    REQUIRE(exists("/\xE2\x82\xAC\xF0\x9F\x98\x80"));

    // A lone surrogate is refused
    Bytes bad;
    putString(bad, { 'a', 0xDC00 });
    REQUIRE(run(SET_OBJECT_PROP_VALUE, { h, PROP_OBJECT_FILE_NAME }, &bad).code
            == 0xA803);

    // Invalid UTF-8 on the volume reads as U+FFFD
    writeFile("/x\xFFy", pattern(1));
    uint32_t x = find(ROOT, "nothing");
    REQUIRE(x == 0);
    bool found = false;
    for (uint32_t o : handles(ROOT)) {
        if (objectInfo(o).name == std::vector<uint16_t>{ 'x', 0xFFFD, 'y' })
            found = true;
    }
    REQUIRE(found);
}
