#!/bin/bash
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# build, flash, side B on 433.5 DMR 1 mW checked, one SMS with capture, trace
. "$(dirname "$0")/env.sh"
n=$1
bash scripts/build_flash_mduv3x0.sh --build-only mduv3x0p_mod > build_logs/$n.log 2>&1 || { grep -E "error" build_logs/$n.log | head; exit 1; }
grep -E "error:" build_logs/$n.log && exit 1
python3 scripts/rtxctl.py dfu >/dev/null; sleep 4; bash scripts/build_flash_mduv3x0.sh mduv3x0p_mod > build_logs/$n-flash.log 2>&1; tail -1 build_logs/$n-flash.log
for i in $(seq 30); do python3 scripts/rtxctl.py ping >/dev/null 2>&1 && break; sleep 0.5; done; sleep 2
python3 scripts/rtxctl.py dual b; sleep 1; st=$(python3 scripts/rtxctl.py status); echo "$st" | sed -n '1p;3p;7,8p'
python3 scripts/rtxctl.py dual status | grep -q "^side B" && echo "$st" | grep -qE "TX +433.50000" && echo "$st" | grep -qE "power +1 mW" || { echo "not where it must be"; exit 1; }
GAIN=20 timeout 45 bash $D/air.sh $n 4 -- python3 $D/txwatch.py 1 sms 2319998 "OPENRTX TEST" | grep -E "10 ms"
python3 scripts/rtxctl.py crash | tail -${2:-5}
scp -q -o BatchMode=yes $USRP_HOST:openrtx-usrp/$n.npy $S/; python3 $D/pw.py $S/$n.npy | head -30
