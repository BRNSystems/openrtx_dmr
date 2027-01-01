#!/bin/bash
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# hit.sh NAME N [KEEP_S]: how often the radio answers
. "$(dirname "$0")/env.sh"
ok=0
for i in $(seq $2); do bash $D/play.sh $1 ${3:-0.3} 2 > $S/o.txt; grep -q "CSBK parity ok a0" $S/o.txt && ok=$((ok+1)); done; echo "$1: $ok/$2"
