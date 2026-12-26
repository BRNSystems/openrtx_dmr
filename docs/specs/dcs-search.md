<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# DCS Code Search

## Behaviour
Settings > FM > Tone search finds the sub-audio of a received FM signal.
It searched CTCSS tones only; it now also finds DCS codes, normal and
inverted. A new entry, "Search for", chooses what it looks for:

- **CTCSS+DCS** (default): the 50 CTCSS tones, then the 104 DCS codes
  normal, then inverted, round again until one is found.
- **CTCSS** or **DCS**: one kind only, a shorter sweep.

As before, the search waits without a carrier, and Enter on the found
tone or code takes it as the channel's RX tone (and the TX tone with
"Search sets: RX and TX"). A DCS code is stored as DCS or DCS inverted.

## How
The AT1846S has one sub-audio detector, either CTCSS or CDCSS. The search
arms it on each probe in turn and reads its flag every 30 ms:

- CTCSS: 300 ms per tone, as before (`TONE_SEARCH_DWELL_MS`).
- DCS: 450 ms per code and polarity (`TONE_SEARCH_DCS_DWELL_MS`): a DCS
  word is 23 bits at 134.4 bit/s, 171 ms, so the detector sees two whole
  words after the 100 ms settling time. Value to confirm on the radio.

A full sweep is 15 s of CTCSS and 94 s of DCS. Faster, later: if the
chip's CDCSS flags report the inverted code while armed on the normal one
(two flag bits exist, `FLAG_CDCSS` and `FLAG_CDCSS_INVERTED`), one probe
covers both polarities; to check on the radio.

## Interfaces
- `core/tone_search.h`: one probe index over CTCSS tones then DCS codes
  (code `i` normal is `CTCSS_FREQ_NUM + 2i`, inverted the next);
  `toneSearch_start(ts, now, kind)`, `toneSearch_probe(index, &type,
  &tone)` gives the enum toneType and the index in its table.
- `interfaces/radio.h`: `radio_probeRxDcs(code, inverted)` arms the CDCSS
  detector on a DCS code; `radio_probeRxCtcss(0)` ends either probe.
- `rtx_toneSearchState(&index)`: index is a probe index (`uint16_t`).
- `rtxStatus_t.toneSearchKind`, setting `tone_search_kind` (0 CTCSS+DCS,
  1 CTCSS, 2 DCS) in two reserved bits after the selcall fields.
