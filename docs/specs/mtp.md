<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# USB Files: the littlefs Volume over MTP

Decided by the user, 2026-12-24: the PC sees the radio's **whole** 16 MB
littlefs volume (the codeplug `/cps/codeplug.rtxc` and `/cps/rxgroups.bin`,
`/log/`, pictures, recordings, every file) and copies files both ways, the
way a phone shows its storage. A PC cannot read littlefs itself, so the
radio answers file requests: the Media Transfer Protocol (MTP 1.1, built on
PTP, ISO 15740). It replaces the earlier USB mass storage design (a separate
FAT disk image inside littlefs), which was reverted.

Written from the MTP 1.1 specification (USB Implementers Forum, "Media
Transfer Protocol v1.1", 2011), the USB Still Image Capture Device
Definition 1.0 (the USB transport of PTP) and ISO 15740 (PTP). No code of
another project was used.

## Behaviour
- **Menu > USB Files**, also Settings > Radio > USB & screen > USB Files (on
  targets with `CONFIG_USB_MTP`): the USB port stops being the serial port and comes back
  as an MTP device; the screen says "Open on the PC". **Back** returns to
  the serial port; so does any other screen taking over (low battery).
  At boot the port is always the serial port.
- **Settings > Radio > USB & screen > USB Files End:** "Back" (default) or "PC Close".
  With "PC Close" the PC's CloseSession (a file manager unmounting the
  device, `jmtpfs` unmounted) or Device Reset also returns to the serial
  port. "Back" is the default because mtp-tools open and close a session
  for every command.
- On the PC the radio appears as a portable device ("OpenRTX"): one storage,
  "Flash", with the folders and files of the volume. Copy to and from the
  radio, make folders, rename, delete (folders with their contents), move.
- The radio keeps running while files are shown: receive, transmit, the log
  thread, the codeplug, the UI. littlefs stays the only writer; the MTP
  thread is one more user of `core/fs.h`, whose mutex serialises every call
  (the UI and log threads take it the same way).
- **No serial port while files are shown:** `rtxctl.py` and the host link
  cannot reach the radio until Back is pressed.
- A volume must be mounted: without one (TYT codeplug in place, never
  migrated) the screen says "No file system" and the port stays serial.

## What the PC sees of files the radio uses
- The radio's own writers open, write and close a file in one go: the log
  thread appends a flush and closes (`core/log.c`), the codeplug driver
  opens the file for each record (`cps_io_fs.c`). littlefs commits a write
  at close, so the PC reads the file as of the last close.
- A file read while the radio appends to it: the PC gets the size it was
  shown when the read started (later bytes wait for the next read). If the
  file shrank meanwhile (log rotation renames `/log/current.txt` away) the
  read ends with zero bytes up to the promised size and the response is
  IncompleteTransfer.
- The PC's listing is refreshed each time it lists a folder: files the radio
  made or removed since appear or vanish then. No events are sent (the
  interrupt endpoint exists, as the class requires, but stays idle), so an
  open Explorer window shows a radio-made file after a refresh (F5).
- A file written by the PC is received into `/.mtp-upload` and renamed over
  its name only when the last byte is in (littlefs renames atomically). An
  unplug, a cancel or a full volume during a copy leaves the old file, or no
  file, never a torn one. A leftover `/.mtp-upload` is removed when the next
  session opens; it is never listed.
- Replacing `/cps/codeplug.rtxc` from the PC takes effect at the next
  restart, as `rtxctl.py put` does: the radio reads channels from the file,
  but the zone and channel counts it read at boot stay until then.
- The PC may delete anything, the codeplug too: it is the user's volume.

## Interfaces
- `core/mtp.h`, `core/mtp.c` (hardware-agnostic, unit tested on Linux): the
  MTP command, data and response phases over a byte stream; the container
  parsing and building, the object table, each operation. A driver calls:
  - `mtp_open(serial)` / `mtp_close()`: allocate the state on the heap,
    free it.
  - `mtp_command(buf, len)`: a command container from the bulk OUT pipe.
  - `mtp_phase()`: data in, data out, response.
  - `mtp_dataIn(buf, len)` / `mtp_dataOut(buf, len)` / `mtp_dataLeft()`:
    the data container in pieces of any size (the transfer buffer).
  - `mtp_response(buf)`: the response container.
  - `mtp_cancel()`, `mtp_reset()`: the class requests Cancel and Device
    Reset.
- `interfaces/usb_files.h`: `usbFiles_start()`, `usbFiles_stop()`,
  `usbFiles_active()`, `usbFiles_closed()`, called by the UI thread.
- `mtp_sessionOpen()`: whether the PC holds a session, for USB Files End.
- `platform/mcu/STM32F4xx/drivers/usb_mtp.cpp`: the still image class on
  the ST USB device library, the endpoints, the MTP thread.

## USB
- One interface, class 6 (still image), subclass 1, protocol 1: bulk IN
  0x81, bulk OUT 0x01, interrupt IN 0x82, the endpoints and FIFOs the serial
  port uses (EP1 IN 512 B, EP2 IN 128 B). The F405 OTG_FS has 3 IN endpoints
  besides EP0; the serial port takes two (data and notification) and MTP
  needs two, so the device is either one or the other, never composite. To
  switch, the radio detaches (soft disconnect, 50 ms) and attaches with the
  other configuration.
- Device descriptor in MTP mode: VID 0x0483, PID 0x5740 as the serial port,
  bcdDevice 2.02 (the serial port is 2.00), product "OpenRTX", serial
  number the 24 hex digits of the MCU unique ID. A serial number different
  from the serial port's makes Windows treat it as another device instance,
  so it does not reuse the CDC driver binding.
- **Windows:** the in-box MTP driver (`wpdmtp.inf`) matches the compatible
  ID `USB\Class_06&SubClass_01&Prot_01`, so no Microsoft OS descriptor is
  needed. The OS descriptor with the extended compat ID "MTP" is only for
  devices whose interface is vendor specific (class 0xFF, as Android uses),
  and answering it would need vendor requests routed through the ST
  library's device request handler. If a Windows check shows the device as
  a camera only, add it then (Open).
- **Linux:** libmtp (gvfs, KDE's kio-mtp, jmtpfs, mtp-tools) probes any
  interface of class 6 and reads the device info; the vendor extension
  string "microsoft.com: 1.0;" marks it MTP rather than plain PTP.
- Class requests on EP0 (still image class): Cancel (0x64, 6 data bytes:
  the code 0x4001 and the transaction ID), Get Device Status (0x67: 4
  bytes, length and code; DeviceBusy while a cancel is handled, else OK),
  Device Reset (0x66: closes the session). Get Extended Event Data (0x65)
  is stalled (not supported, allowed by the class).

## Transport
- Every transaction: a command container on bulk OUT (12-byte header:
  length, type 1, operation code, transaction ID; then up to five 32-bit
  parameters), an optional data container (type 2, same code and ID, in
  the operation's direction), then a response container (type 3) on bulk
  IN. Little endian.
- Data in: the radio sends the container in transfers of the buffer size;
  when its length is a multiple of 64 bytes it ends with a zero-length
  packet. Data out: the radio first receives one packet (the header tells
  the length), then exactly the bytes left, so it never depends on the
  PC's zero-length packet; one that arrives while a command is expected is
  ignored.
- Strings: a count byte (UTF-16 units including the NUL, 0 for an empty
  string) then UTF-16LE. littlefs names are UTF-8, converted both ways
  (surrogate pairs for characters past U+FFFF). A name the PC sends that is
  longer than `FS_NAME_MAX` bytes as UTF-8, empty, ".", "..", contains '/'
  or is the upload name is refused (InvalidParameter / InvalidDataset).

## Objects
- **One storage**, ID 0x00010001: fixed RAM type (3), generic hierarchical
  file system (2), read-write; capacity and free space from `fs_usage()`
  (block size times blocks, free = unused blocks); free objects
  0xFFFFFFFF; description "Flash".
- Folders are association objects (format 0x3001, association type 1,
  generic folder); files are objects with a format from the extension
  (.txt text 0x3004, .wav 0x3008, .bmp 0x3804, .jpg 0x3801, .png 0x380B,
  else undefined 0x3000). Sizes are 32 bits (the volume is 16 MB).
- **Handles:** a table on the heap, one entry per object the PC has been
  shown: the parent's handle, the type, the name (one allocation each,
  name as a flexible array). Handle n is entry n - 1; entries grow by
  doubling. A removed object's entry is freed and its handle is never
  given again in the session (the protocol requires stable handles).
  Paths are rebuilt by walking the parents. Hashing paths to handles was
  rejected: collisions would need a table anyway.
- The table is filled when the PC lists: GetObjectHandles or
  GetNumObjects for a folder reads that folder (adds new names, drops
  vanished ones); for "all objects" (parent 0) every folder of the volume
  in turn, without recursion. At most `MTP_MAX_OBJECTS` (4096) entries;
  past that a listing stops with GeneralError. Memory: about 12 bytes plus
  the name per object, e.g. 20 KB for 1000 objects with 8-character names.
- `PersistentUniqueObjectIdentifier`: the 64-bit FNV-1a hash of the path
  in the low half, so it stays the same across sessions while the path
  does.

## Operations
| Code | Operation | Notes |
|---|---|---|
| 0x1001 | GetDeviceInfo | allowed outside a session |
| 0x1002 / 0x1003 | OpenSession / CloseSession | one session; reopening gives SessionAlreadyOpen; open removes `/.mtp-upload` |
| 0x1004 | GetStorageIDs | one |
| 0x1005 | GetStorageInfo | |
| 0x1006 / 0x1007 | GetNumObjects / GetObjectHandles | storage any or ours; format filter (0 = all); parent 0 = all, 0xFFFFFFFF = root, or a folder |
| 0x1008 | GetObjectInfo | size from `fs_stat()` now; dates empty (littlefs keeps none) |
| 0x1009 | GetObject | streamed from the file in buffer-sized reads |
| 0x101B | GetPartialObject | offset and length, the same stream after a seek |
| 0x100B | DeleteObject | files, and folders with all they contain, without recursion; 0xFFFFFFFF (all) is refused |
| 0x100C / 0x100D | SendObjectInfo / SendObject | folder: made at once; file: free space checked, then received into `/.mtp-upload`, renamed at the end |
| 0x1019 | MoveObject | `fs_rename()` into another folder of the storage |
| 0x1014 / 0x1015 | GetDevicePropDesc / GetDevicePropValue | DeviceFriendlyName (0xD402) only, read only |
| 0x9801 | GetObjectPropsSupported | |
| 0x9802 | GetObjectPropDesc | |
| 0x9803 | GetObjectPropValue | |
| 0x9804 | SetObjectPropValue | ObjectFileName (0xDC07): rename in place |
| 0x95C4 / 0x95C5 | BeginEditObject / EndEditObject | Android extension: opens the file for in-place writes, then closes it; one file at a time (another gives DeviceBusy), End on another handle gives GeneralError |
| 0x95C1 | SendPartialObject | handle, 64-bit offset, length: the data written at the offset, past the end too; needs Begin |
| 0x95C3 | TruncateObject | handle, 64-bit size: cut or extended with zeros; needs Begin |
| 0x95C2 | GetPartialObject64 | GetPartialObject with a 64-bit offset |

The Android operations, and "android.com: 1.0;" in the vendor extension
string, are what Linux file managers (gvfs, kio) need to write into a
file: copying with `cp` into the mount or saving from an editor. Without
them those writes fail with "Operation not supported", while a drag and
drop copy (SendObject) works. littlefs keeps an open file's changes out of
the volume until it is closed, so a file looks unchanged to others during
the edit; EndEditObject, CloseSession, unplugging and Back all close it
and keep what was written. DeleteObject, MoveObject and SetObjectPropValue
end an edit first, since they can change its path.

Object properties: StorageID 0xDC01, ObjectFormat 0xDC02, ProtectionStatus
0xDC03, ObjectSize 0xDC04 (64-bit), ObjectFileName 0xDC07 (settable),
ParentObject 0xDC0B, PersistentUniqueObjectIdentifier 0xDC41 (128-bit),
Name 0xDC44. Not offered: GetObjectPropList / SendObjectPropList (the PC
falls back to the per-object operations), thumbnails, CopyObject, events.
DeviceBusy (a second edit) is among the responses.

Responses: OK, SessionNotOpen, InvalidTransactionID (a data container
whose ID or code does not match), OperationNotSupported,
ParameterNotSupported, InvalidStorageID, InvalidObjectHandle,
DevicePropNotSupported, StoreFull, AccessDenied (the volume refused a write
or a remove), NoValidObjectInfo (SendObject without SendObjectInfo),
InvalidParentObject, InvalidParameter, SessionAlreadyOpen,
IncompleteTransfer, GeneralError; MTP's InvalidObjectPropCode,
InvalidObjectPropValue, InvalidDataset, ObjectTooLarge.

## Memory and threads
- Nothing while not shown. While shown: the MTP state (path buffers, a 512
  B dataset buffer, the object table) and the 2 KB transfer buffer on the
  heap, and the MTP thread's stack; all freed at Back.
- The MTP thread waits on the USB interrupt (endpoint completion, the class
  requests), registered as "mtp" in `rtxctl.py stacks`. Its stack, 3 KB,
  is sized from the measured deepest path, 2092 B (a rename through a
  littlefs directory compact, see `docs/progress/mtp.md`). The stack is
  freed at Back, so the thread writes its lowest free stack to the log
  (`rtxctl.py log`: "mtp: lowest free stack ...") as it ends.
- Everything that may go deep into littlefs (removing an unfinished
  upload) runs in the MTP thread, never in the UI thread.
- Throughput is bounded by the flash: littlefs over the W25Q128 SPI flash
  (page program, 4 KB erases) more than USB full speed. To measure on the
  radio.

## Edge cases
- Unplug or PC crash mid-copy: the upload stays in `/.mtp-upload` (open
  file closed at Back or at the next session), the target file untouched.
- Volume full during a SendObject: the rest of the data is drained, the
  upload removed, the response StoreFull.
- The PC sends a SendObjectInfo for a name that exists: the existing file
  is replaced when the SendObject completes (Windows asks the user first).
- A second SendObjectInfo before SendObject replaces the first.
- Cancel during a data phase: the transfer stops, an upload is removed, the
  next command starts clean.
- A file deleted by the radio while shown: its handle answers
  InvalidObjectHandle until the folder is listed again.

## Tests (Linux, Catch2, `MTP Test`)
On the Linux target's flash file system: container parsing (short, wrong
type, bad length), each operation and its error codes, a GetObject larger
than the buffer streamed in odd piece sizes, GetPartialObject, a
SendObject in pieces with rename on completion, an interrupted SendObject
(cancel and close) leaving the old file, StoreFull, folder delete with
contents, rename and move, the UTF-8/UTF-16 conversion, handle stability
across listings, files appearing and vanishing between listings.

## Radio checks (each needs the user's approval)
1. Enumeration and browsing: Linux (gvfs in a file manager, `jmtpfs`,
   `mtp-detect`, `mtp-files`) and Windows Explorer.
2. Copy from and to the radio, a file larger than 64 KB both ways; compare
   with `rtxctl.py get` after Back.
3. Rename, make and delete a folder with files, move a file.
4. Unplug during a copy to the radio: the old file intact afterwards.
5. The radio's own files during a session: the log grows, a channel edited
   on the radio, then listed and read on the PC.
6. Throughput both ways (seconds for a 1 MB file).
7. Back while the PC has the device open; the serial port and `rtxctl.py`
   afterwards.
8. Stack: `rtxctl.py stacks` after a large copy each way.

## Isolation
`CONFIG_USB_MTP` (needs `CONFIG_FLASH_FS`), in `hwconfig.h`. Commits:
docs (this spec), core (`core/mtp.c`, test), driver (`usb_mtp.cpp`,
`interfaces/usb_files.h`), ui (menu entry, screen, strings), build (flag on
MD-UV3x0), docs (progress, host link note).

## Open
- Whether Windows needs the Microsoft OS descriptor after all (see USB).
- Events (ObjectAdded / ObjectRemoved) for files the radio makes during a
  session: later, if wanted.
- GetObjectPropList, which makes large listings faster on Windows: later,
  if the listing speed is a problem.
