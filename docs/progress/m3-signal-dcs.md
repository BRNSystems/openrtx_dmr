<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# M3: Signal level, DCS, tone tail (branch `m3-signal-dcs`)

Branch from `mduv3x0p-features` at `89802ffc`. Specs:
[rssi-squelch-dbm](../specs/rssi-squelch-dbm.md),
[dcs](../specs/dcs.md), [tone-tail](../specs/tone-tail.md). No reference
repo was opened in this session.

## Done
- docs: specs updated before the code (offset in the rtx layer, host link
  commands, migration, tone tail without the unknown CTCSS phase reversal).
- `CONFIG_RSSI_CAL` (MD-UV3x0 and Linux emulator):
  - core: `core/rssi.c` + test `RSSI and Squelch Test`; settings appended
    (`sqlDbm`, `rssiOffsetVhf`, `rssiOffsetUhf`), migration in `state_init`.
  - rtx: `rtx_getRssi()` adds the RX band offset, `rtx_getRawRssi()`;
    FM squelch in dBm (hysteresis ±1 dB unchanged).
  - ui: squelch keys step 1 dB; FM mode line shows `-97dBm`; for 2 s after
    a change `SQL -98dBm S4` on the mode line and in the macro menu title.
  - host link: STATUS + raw RSSI, squelch, offsets; `SET_RSSI_CAL` 0x0C,
    `SET_SQUELCH` 0x0D (0x0B, 0x0C on this branch; moved when merged). rtxctl: `rssi-cal VHF UHF`, `rssi-cal --measure
    DBM`, `squelch DBM`; tests in `scripts/test_rtxctl.py`.
- `CONFIG_TONE_TAIL` (MD-UV3x0): AT1846S `enableTxDcsTurnOff()` (134.4 Hz),
  `disableTxSubaudio()`; `radio_setToneTail()`; settings appended
  (`toneTail` 2-bit, `toneTailMs`); OpMode_FM tail state (PTT again resumes,
  txDisable stops at once); FM menu "Tone tail", "Tail time".
- DCS review (spec side only): LED read the DCS flags without an RX tone
  (fixed); Golay polynomial re-cited from the code's definition.
- Tested: `meson test` 38/38 OK; all requested ARM targets build without
  new warnings (before the last ui commit); emulator: status, rssi-cal,
  --measure, squelch, ERANGE paths, FM line and squelch bar on screen.

## State (end of session)
- All M3 code committed; full build (`_mod`, `mduv3x0p`, `mduv3x0`,
  `md3x0`, `gd77`, `mod17`, `dm1701`, `openrtx_linux`) without new
  warnings, `meson test` 38/38, `scripts/test_rtxctl.py` OK.
- Size of `openrtx_mduv3x0p_mod` against `89802ffc`: flash +1396 B
  (436 744 -> 438 140), CCM +48 B, heap unchanged. Budget 2 KB.
- Emulator: squelch text seen in the macro menu title
  (`SQL -94dBm S5`), `FM -97dBm` on the mode line.
- Not done: building every intermediate commit (only the two flag-enable
  points and the tip were built); the clean-room comparison of the DCS
  code with RadioFoundry (separate session).

## Decisions
- Offset applied once in `rtx.cpp`, not in `radio_UV3x0.cpp`.
- Settings fields exist on every target (layout independent of flags).
- Band split for offsets at 300 MHz.
- CTCSS tail = tone off with carrier kept, until the phase reversal
  register is known; DCS tail = 134.4 Hz tone. Tail default off, 200 ms.
- Erased offset fields (0xFF = −1 dB) are accepted as valid; on the MDx
  NVM a grown settings_t resets to defaults anyway.

## Open questions
1. S9 for VHF/UHF: −73 dBm (OpenRTX now) or −93 dBm (IARU R.1)?
2. AT1846S CTCSS phase reversal register (datasheet needed).
3. Can the AT1846S detect the 134.4 Hz turn-off while CDCSS detection runs?
4. DCS turn-off as 134.4 Hz for ≈200 ms: no standards document at hand.
5. Low byte of AT1846S reg 0x1B (noise): meaning unknown, unused.
6. DCS clean-room comparison with RF `subaudio.c` / `at1846s.c` still needs
   the separate review session (progress open question 4).

## Radio checks (none done; need approval to flash)
1. Signal generator −120/−100/−80 dBm, VHF and UHF: raw RSSI; set offsets
   with `rtxctl.py rssi-cal --measure`; corrected RSSI within 1-2 dB.
2. Squelch opens within 2 dB of its setting; closes 2 dB lower; fresh
   boot in FM: is the squelch still always open (user report)?
3. DCS D023N and D754I both ways against a commercial radio; wrong code
   keeps the squelch closed; LED orange only with an RX tone.
4. Tone tail on a CTCSS and a DCS channel: no squelch tail on the other
   radio; PTT again during the tail: no carrier gap; TX state for the tail.
5. TYT CPS codeplug round trip with DCS channels.
