<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Noise squelch (AT1846S, MD-UV3x0)

The RSSI squelch opens on signal strength. A noise squelch opens on how
quiet the demodulated audio is: a weak but clean carrier opens it, a strong
interferer with noise on it does not. Both are kept and a setting chooses.

## Hardware values

| Value | Meaning | Source |
|---|---|---|
| reg 0x1B bits 7..0 | noise level of the received audio, lower is cleaner | Phantom-OpenGD77, MDUV380_firmware, radioHardwareInterface.c (the read of reg 0x1B into the noise value); verify on radio |
| reg 0x1B bits 15..8 | RSSI, already read by `AT1846S::readRSSI()` | same |
| threshold 70 - 3 (level - 1), level 1..21 | open when noise < threshold | Phantom-OpenGD77, trx.c (TRX_SQUELCH_MAX, TRX_SQUELCH_INC); verify on radio |
| 3 | closing hysteresis, in noise counts | Phantom-OpenGD77, trx.c (TRX_SQUELCH_HIST) |

Only the values were taken; the code is written from this page.

## Behaviour

- `sql_mode`: RSSI (as before, default), Noise, or Both (open only while
  both are open).
- `noise_sql`: level 1 (opens on almost anything) to 21 (only a clean
  signal), default 10.
- Closed: opens when noise < threshold. Open: closes when
  noise > threshold + 3.
- The check runs where the RSSI squelch runs, `rtx_squelchUpdate()`, so FM
  and the modes using it get it alike.
- Settings > FM: "Sql type", "Noise sql".
