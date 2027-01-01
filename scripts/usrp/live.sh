#!/bin/bash
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# live.sh MODE CMD...: messages the radio reports while the B210 sends
. "$(dirname "$0")/env.sh"
m=$1; shift
python3 scripts/rtxctl.py mode $m >/dev/null; sleep 0.5
timeout 60 python3 -u $D/watch.py 55 > $S/w_$m.txt 2>&1 & w=$!
ssh -o BatchMode=yes $USRP_HOST "cd ~/openrtx-usrp && B210_WAIT=30 ./b210-run openrtx timeout 40 $* 2>&1 | grep -E 'sent|rror|busy' | tail -1"
sleep 1; kill $w; wait $w 2>/dev/null; echo "== $m"; grep -v "^[0-9.]* (" $S/w_$m.txt | cut -c1-220 | head -8
python3 - $S/w_$m.txt <<'P'
import re,sys
v=[]; 
for l in open(sys.argv[1]):
    h=re.findall(r"'([0-9a-f]+)'",l)
    if len(h)>1 and '(' in l: v.append((float(l.split()[0]),int.from_bytes(bytes.fromhex(h[1][34:38]),'little',signed=True),l.split('(')[1][:4]))
print('RSSI max',max(x[1] for x in v),'time above -80:',round(sum(.03 for x in v if x[1]>-80),2),'states',sorted(set(x[2] for x in v)))
P
