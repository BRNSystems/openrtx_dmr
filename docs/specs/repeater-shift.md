<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Repeater Shift and Band Plan

## Behaviour
In the VFO, a key sets the TX offset: simplex, +, −, with the offset by band
(600 kHz on 2 m, 7.6 MHz or 5 MHz on 70 cm by region) or entered by hand; an
"auto" setting picks the shift from the IARU region's band plan.

## Interfaces
`core/bandplan.c`: table of repeater sub-bands per region, `bandplan_shift(freq,
region)`; settings (appended): region, auto on/off.

## Hardware facts
None (frequency arithmetic).

## Edge cases
Offset puts TX outside the radio's bands: refuse and keep simplex.

## Tests
Host: shifts per region at band edges.

## Isolation
`CONFIG_BANDPLAN`.
