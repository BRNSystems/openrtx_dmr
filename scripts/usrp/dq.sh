#!/bin/bash
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# dq.sh LABEL [FREQ]: 1.2 s of DMR voice, how many bursts are as they should be (4 headers, then every 6th, end)
. "$(dirname "$0")/env.sh"
f=${2:-433.5}; python3 scripts/rtxctl.py mode dmr >/dev/null; python3 scripts/rtxctl.py freq $f >/dev/null; sleep .7
bash $D/cap2.sh dq 4 $f ptt 1.2 >/dev/null; echo "$1: $(python3 $D/dmrdec.py $S/dq.npy 2>&1 | grep -oE 'corr [0-9.]+' | awk '{printf "%s", ($2>.95)?"O":"x"}')"
