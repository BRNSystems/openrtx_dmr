#!/bin/bash
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# usage: sweep.sh label gains... ; counts exact decodes of 6 pages per gain
. "$(dirname "$0")/env.sh"
L=$1; shift
timeout 600 python3 scripts/rtxctl.py monitor > $S/mon_$L.txt 2>&1 &
sleep 2
for g in "$@"; do
  for i in 1 2 3 4 5 6; do
    python3 scripts/sdr_test.py pocsag-tx --freq 433.5 --offset 803 --ric 8 --text "G$g N$i QUICK BROWN FOX" --gain $g >/dev/null 2>&1
  done
done
sleep 3; kill %1 2>/dev/null
for g in "$@"; do echo "$L gain $g: $(grep -c "G$g N[0-9] QUICK BROWN FOX$" $S/mon_$L.txt)/6 exact, $(grep -c "G$g " $S/mon_$L.txt) any"; done
