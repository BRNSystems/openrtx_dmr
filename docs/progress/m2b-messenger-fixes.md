<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# M2b. Messenger Fixes: Progress

Branch `m2b-messenger-fixes`, from `m2-review-fixes` at `6b56591f`: the
"Left, found while fixing" items of
[m2-review-fixes.md](m2-review-fixes.md), except the rtx stack size and the
inbox location. Nothing flashed or tried on a radio.

## State

1. Messenger sends keep the modes' message settings: done,
   built and tested. One shared buffer in `state_t`
   (`messengerText`, `messengerDestination`, `messengerDestinationCall`,
   gated on RTTY/POCSAG/CW/APRS) replaces `rttySmsText`/`rttySmsDestination`;
   POCSAG, CW/Hell/DTMF (UI and host link) and APRS send from it.
2. `threads.c` takes `state.smsTxRequest` outside `state_mutex`: done.
   Copied and cleared inside the locked `ui_updateFSM` section when
   `sync_rtx` is set (UI thread, not rtx: allowed).
3. `OpMode_RTTY` increments `rtty_sms_sequence`: done. An
   `rttySmsSent` counter in `rtxStatus_t` (kept across a configuration
   copy in `rtx_task()`), the UI adds the difference to the setting on
   EVENT_STATUS; the mode only reads the setting.
4. CW sync dropout: to do. Plan: the configuration stops carrying
   `cwCarrierKeying` (threads.c drops it), `rtx_task()` keeps the status
   value across a copy; the CW mode sets it from the setting when idle.

Extra found: `OpMode_POCSAG::startTx()` writes `settings.pocsag_baud` from
the rtx thread (fix with a local).

## Next step

Fix 4 (CW keying), then the POCSAG baud write, each built with
`/tmp/claude-1000/s/668939400526/scratchpad/build.sh` (devcontainer
command of the task) and committed.

## Open questions

- APRS: nothing but the messenger uses `aprs_message_to`/`_text`; the
  messenger no longer writes them, its default addressee is the last APRS
  addressee of the session, else the setting.
