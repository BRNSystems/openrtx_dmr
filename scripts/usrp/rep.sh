#!/bin/bash
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# rep.sh NPY N FREQ: play it N times to the radio in its present mode; one log line each
. "$(dirname "$0")/env.sh"
python3 scripts/rtxctl.py freq $3 >/dev/null; sleep .3; a=$(date -u +%T)
ssh -o BatchMode=yes $USRP_HOST "cd ~/openrtx-usrp; for k in \$(seq $2); do B210_WAIT=30 timeout 60 ./b210-run openrtx python3 iqplay.py $1 $3 \$((37+k%3*4)) 2>&1 | grep -E 'rror'; done"; sleep .5
python3 scripts/rtxctl.py events | awk -v a=$a '$2>=a' | cut -c12-110
