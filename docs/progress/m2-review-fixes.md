<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# M2. Review Fixes: Progress

Milestone M2 of [MDUV380_WORK_PLAN.md](../../MDUV380_WORK_PLAN.md): the nine
open findings of `MDUV380_PROGRESS.md` phase 4, spec in
[docs/specs/review-fixes.md](../specs/review-fixes.md). Branch
`m2-review-fixes`, from `mduv3x0p-features` at `89802ffc`. Nothing here was
flashed or tried on a radio.

## State

All nine findings fixed, one commit each, txDisable first:

| Commit | Finding | Test |
| --- | --- | --- |
| `80a7f634` rtx: stop data transmissions when TX gets disabled | data modes keep sending after txDisable (safety) | radio |
| `16625932` rtx: send Hellschreiber and DTMF as audio under CW carrier keying | Hell/DTMF without RF under carrier keying (the `stash@{0}` work, reviewed) | radio |
| `963bbd8d` core: accept no more DMR bursts than the packet buffer holds | 42 bursts overrun the 500-byte buffer | `Host Link Frame Test`, `test_rtxctl.py` |
| `cd78496c` rtx: keep a messenger TX request until the rtx thread takes it | request lost by a second sync | radio (see below) |
| `7846aaa1` rtx: copy the DMR RX group with the configuration | RX group read while the UI rewrites it | build only |
| `b5e50b0a` ui: clear the FM tones when the mode cycle comes back from DMR | FM tones from DMR data after the cycle | radio |
| `14d66999` core: do not save the settings while receiving | flash erase stalls the CPU during RX | radio |
| `7cf17b28` rtx: send a messenger RTTY message without touching the RTTY settings | RTTY message changes the RTTY settings for good | radio |
| `cd39657f` protocols: keep the inbox from erasing data that is not its own | inbox at 0xF00000 may overlap the TYT contact database | `SMS History Test` (3 new sections) |

Each commit was built in the devcontainer (`openrtx_linux`,
`openrtx_mduv3x0p`, `openrtx_mduv3x0p_mod`, `openrtx_mduv3x0`,
`openrtx_md3x0`, `openrtx_gd77`, `openrtx_mod17`) and passed `meson test`
(37 of 37), `test_rtxctl.py` and `test_size_report.py`. The formatter
touches only the seven files already listed in `MDUV380_PROGRESS.md`
(reverted).

Size against `89802ffc` (`size_report.py`): `openrtx_mduv3x0p` flash
+552 B, smallram +184 B; `openrtx_mduv3x0p_mod` flash +616 B, smallram
+184 B (the 128 B RX group copy, the 25 B RTTY message, `last_state`).
Budget ≈ 1 KB: met.

## Decisions

- **txDisable.** Each data OpMode checks `txDisable` at the top of its TX
  branch and stops with its own `finishTx()`/`stopTx()`, status OFF; the
  next update re-enters RX. PTT is still held after a stop, and the modes
  wait for its release, so leaving the menu does not restart the
  transmission. M17 text messages stop, call `radio_disableRtx()` and count
  as ended (`smsTxGeneration`). The voice modes (FM, M17 voice, YSF) end on
  PTT release as before; the spec does not cover them.
- **CW keying.** The `stash@{0}` patch was applied with `git stash show -p |
  git apply` (the stash is untouched), reviewed, and kept, with one
  expression split for the formatter. The CW mode owns
  `rtxStatus.cwCarrierKeying` while a job runs: audio for Hell and DTMF (and
  for CW with audio keying), restored from the setting when the job ends.
  A configuration sync during a Hell or DTMF job applies the setting's
  value once before the mode puts audio back in the same update: a dropout
  of one radio reconfiguration, no carrier keying.
- **Messenger request.** A new `rtx_requestSmsTx()` latches the request
  under the configuration mutex; `rtx_task()` takes it after the
  configuration in the same locked section, so a request posted with a mode
  change is taken with or after that mode. The request no longer travels in
  `rtx_cfg`. No host test: `rtx.cpp` links every OpMode and the radio.
- **DMR RX group.** Copied into a 32-entry buffer of the rtx thread while
  it holds the mutex, rather than growing `rtxStatus_t` (copied by value
  onto stacks by `rtx_getCurrentStatus()`).
- **FM tones.** Only the macro-key cycle is changed: entering FM from a mode
  at or after DMR in the cycle (DMR, DMR2, YSF) clears `channel.fm`, since
  the cycle gave the channel the DMR defaults on the way. Coming back from
  CW, SSTV, ... before DMR keeps the tones. The channel editor and the host
  link already reset the union.
- **Settings save.** Also waits while `rtx_rxSquelchOpen()`: FM squelch,
  a DMR call, M17 or YSF reception. The data modes report no squelch, so a
  save may still happen while one decodes.
- **RTTY message.** `state.rttySmsText`/`rttySmsDestination` (under
  `CONFIG_RTTY`) carry the messenger's message; `OpMode_RTTY::startTx()`
  always frames it as an SMS. The RTTY transport is refused in builds
  without `CONFIG_RTTY` (it switched to a mode that does not exist there).
- **Inbox region.** Checked per sector just before each erase, not as a
  scan of the 256 KB at boot: a sector is the inbox's when it is all 0xFF,
  or when any slot starts with the inbox magic (damaged records included).
  Anything else: nothing erased, the store latches `foreign` and every
  later append returns `-EEXIST`; with `ENABLE_STDIO` it prints once.
  Messages already stored can still be read.

## Left, found while fixing (not fixed here)

- `OpMode_DMR::configure()` puts a `struct dmrConfig` with a 32-entry RX
  group (≥ 128 B) on the 512 B rtx stack; `rtx_task()` holds about 90 B of
  SMS fields while it copies a configuration. Both belong in the stack
  report (Resume here, "Open, stacks").
- The messenger's POCSAG, CW/Hell/DTMF and APRS sends still overwrite the
  mode's own message settings (`pocsag_text`/`pocsag_ric`, `cw_text`,
  `aprs_message_*`), the same kind of bug as the RTTY one.
- `threads.c` reads and clears `state.smsTxRequest` outside `state_mutex`,
  which the host link holds when it sets it.
- `OpMode_RTTY` increments `state.settings.rtty_sms_sequence` from the rtx
  thread.
- The TYT flash layout (open question 2) still decides whether the inbox
  can stay at 0xF00000.

## Radio checks (for the user; none done)

1. POCSAG, RTTY, APRS, SSTV, CW (audio and carrier keying), Hell, DTMF,
   M17 text message: start a transmission, hold PTT and enter a menu (or
   otherwise set txDisable): RF stops within a frame, the red LED goes off,
   leaving the menu with PTT still held does not restart TX.
2. CW keying set to carrier: send a messenger Hell and a DTMF message: RF
   and audio go out; then key plain CW with PTT: carrier keying as before.
3. Messenger: send a message right after changing a setting (two syncs in a
   row): it goes out once, not lost, not twice.
4. Macro key 5 cycle FM → ... → DMR → ... → FM: the FM screen shows no tone
   and the radio sends none; FM → CW → FM keeps the channel's tone.
5. DMR with an RX group: switch channels while a group call is received;
   the group filter keeps working.
6. Change a setting while receiving an FM signal (squelch open) or a DMR
   call: no audio gap; the setting is saved a few seconds after the signal
   ends (check after a power cycle).
7. Messenger RTTY message: afterwards the RTTY mode's own text, SMS switch
   and destination are as before; the message is received as an RTTY SMS.
8. Inbox: on a radio with the TYT contact database loaded, receive a
   message; with a debug build look for "sms history: other data at
   0x00F00000"; in either case read the CSV database in the stock CPS
   afterwards to confirm it is intact (needs the backup of M1 first).
