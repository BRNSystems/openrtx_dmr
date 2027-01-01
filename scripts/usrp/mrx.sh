#!/bin/bash
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# mrx.sh FILE DEV: play and print the new log lines
. "$(dirname "$0")/env.sh"
b=$(python3 scripts/rtxctl.py events | head -1); ssh -o BatchMode=yes $USRP_HOST "cd openrtx-usrp; B210_WAIT=30 timeout 60 ./b210-run openrtx python3 sdr_test.py --port B fm-tx --freq 433.5 --gain 45 --deviation $2 mr/$1.wav 2>&1 | grep -i rror"; sleep 1.5; echo "$1:"; python3 scripts/rtxctl.py events | awk -v b="$b" '$0==b{exit}{print}' | cut -c12-120
