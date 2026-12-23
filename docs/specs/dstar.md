<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# D-STAR

The plan is [../../MDUV380_MODE_PLAN.md](../../MDUV380_MODE_PLAN.md) section 1
(air interface, vocoder import, commits). Additions from this review:

- GMSK cannot go through the HR_C6000 symbol TX (4FSK only,
  [hrc6000-symbol-tx.md](hrc6000-symbol-tx.md)): TX keeps the PWM line-in
  path; RX may use the FM copy (0-2.75 kHz band, unverified for 4800 bit/s
  GMSK) on stock radios.
- The AMBE 3600x2400 decoder comes from mbelib-neo (GPL-2.0-or-later, a
  library import that the plan already names). Under the clean-room rule this
  is "reusing a library": **needs your approval** before import.
- TA8BMO claims D-STAR on this radio but its source is not published.

## Isolation
`CONFIG_DSTAR`; needs `CONFIG_DMR` (codec thread).
