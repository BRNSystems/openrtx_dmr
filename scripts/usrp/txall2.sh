#!/bin/bash
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
. "$(dirname "$0")/env.sh"
r() { python3 scripts/rtxctl.py "$@"; }
one() { m=$1; secs=$2; shift 2; r mode $m >/dev/null; [ $m = dmr2 ] && r dmr --cc 1 --ts 1 >/dev/null; sleep 0.6; st=$(r status); echo "$st" | grep -qE "TX +433.50000" && echo "$st" | grep -qE "power +1 mW" || { echo "$T: wrong frequency or power, skipped"; return; }
 n=t_$T; rm -f $S/$n.npy; GAIN=25 timeout 80 bash $D/air.sh $n $secs -- python3 scripts/rtxctl.py "$@" > $S/$n.log 2>&1; scp -q -o BatchMode=yes $USRP_HOST:openrtx-usrp/$n.npy $S/ || { echo "$T: no recording"; return; }; echo "== $T: $(echo "$st" | head -1) $(python3 $D/pw.py $S/$n.npy | sed -n '1p;3,5p' | tr '\n' '|')"; }
T=dmr2 one dmr2 4 ptt 1.2
T=m17v one m17 4 ptt 1.2
T=ysf one ysf 4 ptt 1.2
T=hell one cw 7 hell "TEST"
