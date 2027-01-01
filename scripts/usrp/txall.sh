#!/bin/bash
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
. "$(dirname "$0")/env.sh"
r() { python3 scripts/rtxctl.py "$@"; }
one() { m=$1; secs=$2; shift 2; r mode $m >/dev/null; sleep 0.6; st=$(r status); echo "$st" | grep -qE "TX +433.50000" && echo "$st" | grep -qE "power +1 mW" || { echo "$m: wrong frequency or power, skipped"; return; }
 n=t_$T; GAIN=25 timeout 60 bash $D/air.sh $n $secs -- python3 scripts/rtxctl.py "$@" > $S/$n.log 2>&1; scp -q -o BatchMode=yes $USRP_HOST:openrtx-usrp/$n.npy $S/; echo "== $T: $(grep '10 ms' $S/$n.log) $(python3 $D/pw.py $S/$n.npy | sed -n '1p;3,6p' | tr '\n' '|')"; }
T=pocsag one pocsag 4 pocsag 1234 "OPENRTX TEST"
T=aprs one aprs 4 aprs N0CALL-1 "OPENRTX TEST"
T=m17 one m17 4 m17 ALL "OPENRTX TEST"
T=rtty one rtty 12 rtty 0 "TEST"
T=cw one cw 9 cw "TEST"
T=dtmf one cw 5 dtmf "1234"
