<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# M2b. Messenger Fixes: Progress

Branch `m2b-messenger-fixes`, from `m2-review-fixes` at `6b56591f`: the
"Left, found while fixing" items of
[m2-review-fixes.md](m2-review-fixes.md), except the rtx stack size and the
inbox location. Nothing was flashed or tried on a radio.

## State

All four done, plus one found on the way:

| Commit | Fix |
| --- | --- |
| `3c77f1fc` rtx: send messenger messages without touching the modes' settings | POCSAG, CW/Hell/DTMF, APRS (and RTTY) |
| `a9abd3ef` core: take the messenger request under the state mutex | `state.smsTxRequest` race |
| `0a1d8f3d`-ish rtx: let the UI advance the RTTY SMS sequence number | `rtty_sms_sequence` from the rtx thread |
| rtx: leave the CW keying flag to the CW mode | CW sync dropout |
| rtx: keep the POCSAG mode from rewriting the baud rate setting | extra: `pocsag_baud` from the rtx thread |
| rtx: format the messenger and POCSAG baud changes | clang-format on the new lines |

(`git log 6b56591f..` for the exact hashes.) Each commit built in the
devcontainer (`openrtx_linux`, `openrtx_mduv3x0p_mod`, `openrtx_mduv3x0p`,
`openrtx_mduv3x0`, `openrtx_md3x0`, `openrtx_gd77`, `openrtx_mod17`), no
new warnings, `meson test` 37 of 37; `test_rtxctl.py` and
`test_size_report.py` pass. The formatter touched only the seven known
files outside this work (reverted) and the new lines (committed).

Size against `6b56591f` (`arm-none-eabi-size`): `openrtx_mduv3x0p` text
+64 B, bss +112 B; `openrtx_mduv3x0p_mod` the same. The RAM is the
82-byte messenger buffer, in `state` and in the UI's `last_state` copy,
minus the 25-byte RTTY buffer it replaces.

## Decisions

- **Messenger message.** One buffer in `state_t`, gated on RTTY, POCSAG,
  CW or APRS: `messengerText` (`MESSENGER_TEXT_MAX` 67, the APRS
  message; a preprocessor check in `ui.c` fails the build if a mode's
  maximum grows past it), `messengerDestination` (RTTY ID or POCSAG RIC),
  `messengerDestinationCall` (APRS addressee). It replaces
  `rttySmsText`/`rttySmsDestination`. Each mode sends from it when the
  request is the messenger's, from its own settings otherwise; the host
  link's CW/Hell/DTMF send uses it too. M17 and DMR keep their own
  buffers (no mode setting to protect; merging them would save about
  150 B more, left for later).
- **Recipient defaults.** The messenger no longer remembers the last
  POCSAG RIC in the settings: the default is the POCSAG mode's RIC, as
  for RTTY since `7cf17b28`. APRS: nothing else uses `aprs_message_to`;
  the default addressee is the last APRS addressee of the session
  (`messengerDestinationCall`), else the setting.
- **Request handoff.** The UI thread copies and clears
  `state.smsTxRequest` inside its locked `ui_updateFSM` section, when a
  sync is due, then posts it with `rtx_requestSmsTx()` after the
  configuration. The UI thread, not the rtx thread, takes the mutex.
- **RTTY sequence.** `rtxStatus.rttySmsSent` counts the SMS the RTTY
  mode starts, kept across configuration copies in `rtx_task()`. The UI,
  on each status event and under the state mutex, adds the difference to
  `settings.rtty_sms_sequence`. The mode only reads the setting; a send
  takes seconds, so the next one reads the advanced value.
- **CW keying.** The configuration no longer carries `cwCarrierKeying`;
  `rtx_task()` keeps the status value across a copy, and the CW mode
  sets it from `settings.cw_keying` whenever it is idle (it read the
  setting already). The radio reads the flag only in `radio_enableTx()`
  and `radio_updateConfiguration()`, after the CW mode's update, so a
  stale value at a mode switch never reaches the air. The mode's
  per-update "keep audio" call during a job is gone.
- **POCSAG baud.** An unknown rate is sent at 1200 baud locally.

## Left

- Text handed over by pointer (Hellschreiber) may still be overwritten by
  a second messenger send during a transmission, as with `cw_text`
  before.
- The rtx stack report and the inbox location (from M2) are unchanged.

## Radio checks (for the user; none done)

1. Messenger POCSAG page to a RIC other than the POCSAG mode's: it is
   received; afterwards the POCSAG settings (RIC, text) are unchanged and
   PTT in POCSAG sends the mode's own page.
2. Messenger CW, Hellschreiber and DTMF, and the same sent by `rtxctl`:
   received; the CW mode's message is unchanged and PTT in CW sends it.
3. Messenger APRS message: received by the addressee; composing another
   APRS message offers that addressee again.
4. Messenger RTTY message twice, then the RTTY mode's own SMS with PTT:
   three different sequence numbers on the receiver; after a power cycle
   the sequence continues (setting saved).
5. CW keying set to carrier: during a Hellschreiber or DTMF send, change
   a setting (or the host link sends a config): no RF or audio dropout;
   then PTT in plain CW still keys the carrier. Change the keying setting
   between sends: the next CW send uses the new one.
6. `rtxctl` send while the user changes a setting at the same moment: the
   message goes out once.
