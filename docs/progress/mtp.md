<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Progress: mtp

Branch `mtp` from `6a4b4d52`. Spec: `docs/specs/mtp.md`.

Size `openrtx_mduv3x0p_mod`: before 494 932 / 2 248 / 75 816; with
`CONFIG_USB_MTP` 503 772 / 2 392 / 75 888. Heap while shown: state ~1 KB,
2 KB transfer buffer, 3 KB stack, object table.

## Done
- docs spec, core `core/mtp.c` + `MTP Test`, driver `usb_mtp.cpp` +
  `interfaces/usb_files.h`, setting `usbFilesExit`, ui USB Files / USB
  Files End, flag on MD-UV3x0.

## Stack
`mtpThreadFunc` 2092 B deepest (rename -> littlefs compact), stack 3072 B;
`usbFiles_stop` 128 B in the UI thread. The thread logs its lowest free
stack when it ends.

## Decisions
No MS OS descriptor (class 06/01/01 binds wpdmtp); distinct USB serial
(MCU UID), bcdDevice 2.02; heap handle table refreshed per listing;
uploads via `/.mtp-upload` + rename; no events, no GetObjectPropList.

## Merge notes
Regenerate `voiceprompts.vpc`; no host link codes used.

## Radio checks (none done, need approval)
See `docs/specs/mtp.md` "Radio checks".
