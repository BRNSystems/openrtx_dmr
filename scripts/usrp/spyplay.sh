#!/bin/bash
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# spyplay.sh NAME LABEL [REF]: replay, and the bits the radio's chip got wrong
. "$(dirname "$0")/env.sh"
python3 -u scripts/rtxctl.py spy > $S/spy.txt 2>&1 & P=$!
sleep 1.5; bash $D/play.sh $1 5 1 1 >/dev/null; sleep 2; kill -INT $P; wait $P 2>/dev/null
echo "$2: $(python3 $D/cmp2.py $S/${3:-en}.hex $S/spy.txt)"; sleep .5
