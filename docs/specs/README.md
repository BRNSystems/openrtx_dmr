<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Feature Specs

One file per feature, written in our own words from the reference projects'
behaviour and the hardware documents ([../references.md](../references.md),
[../hardware-facts.md](../hardware-facts.md)). No code excerpts. An
implementation session works from these files, the chip documents and the
OpenRTX architecture, **without opening the reference repos**.

Every spec has the same sections: Behaviour, Interfaces, Hardware facts,
Edge cases, Tests, Isolation (build flag, module, commits), Open.

Isolation rule for all features: one `CONFIG_` flag per feature in the
target's `hwconfig.h`, the feature in its own module (`openrtx/src/...` or
`platform/drivers/...`), and one commit per layer (protocol or core, rtx,
driver, ui, host link, docs), so a feature can be switched off or reverted
alone.

| Spec | Milestone |
|---|---|
| [backup-restore.md](backup-restore.md) | M1 |
| [size-report.md](size-report.md) | M1 |
| [review-fixes.md](review-fixes.md) | M2 |
| [rssi-squelch-dbm.md](rssi-squelch-dbm.md) | M3 |
| [dcs.md](dcs.md) | M3 |
| [tone-tail.md](tone-tail.md) | M3 |
| [scan.md](scan.md) | M4 |
| [dfu-entry.md](dfu-entry.md) | M1 follow-up |
| [diagnostics.md](diagnostics.md) | M1 follow-up |
| [dual-watch.md](dual-watch.md) | M5 |
| [band-scope.md](band-scope.md) | M6 |
| [fox-hunt.md](fox-hunt.md) | M6 |
| [stock-rx-tap.md](stock-rx-tap.md) | M7 |
| [hrc6000-symbol-tx.md](hrc6000-symbol-tx.md) | M8 |
| [hrc6000-fm-copy.md](hrc6000-fm-copy.md) | M8 |
| [digital-on-stock.md](digital-on-stock.md) | M9 |
| [sstv-rx.md](sstv-rx.md) | M10 |
| [sstv-save.md](sstv-save.md) | M10 follow-up |
| [flash-files.md](flash-files.md) | M11 |
| [mtp.md](mtp.md) | M11 follow-up |
| [log.md](log.md) | M11 |
| [event-log.md](event-log.md) | M12 |
| [repeater-shift.md](repeater-shift.md) | M12 |
| [tx-status.md](tx-status.md) | M12 |
| [m17-extras.md](m17-extras.md) | M13 |
| [dstar.md](dstar.md) | M14 |
| [aes256.md](aes256.md) | experimental |
| [file-transfer.md](file-transfer.md) | plan 6 |
| [ip-over-dmr.md](ip-over-dmr.md) | plan 6b |
| [ip-over-m17.md](ip-over-m17.md) | after 6b |
| [m17-fast.md](m17-fast.md) | after 6b, experimental |
| [net-tools.md](net-tools.md) | ping and packets heard, plan |
| [games.md](games.md) | plan 10 |
| [automation.md](automation.md) | scripts on the radio |
