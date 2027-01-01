#!/bin/bash
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
. "$(dirname "$0")/env.sh"
python3 scripts/rtxctl.py freq $2 >/dev/null; sleep .5; b=$(python3 scripts/rtxctl.py events | head -1); ssh -o BatchMode=yes $USRP_HOST "cd openrtx-usrp; B210_WAIT=30 timeout 60 ./b210-run openrtx python3 iqplay.py $1.npy $2 ${3:-41} 2>&1 | grep rror"; sleep 1.5; echo "$1 $2: $(python3 scripts/rtxctl.py events | awk -v b="$b" '$0==b{exit}{print}' | grep -c 'MSG DMR')"
