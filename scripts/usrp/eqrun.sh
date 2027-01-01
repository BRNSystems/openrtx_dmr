#!/bin/bash
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
. "$(dirname "$0")/env.sh"
( ssh $USRP_HOST "cd ~/openrtx-usrp; B210_WAIT=20 timeout 35 ./b210-run openrtx python3 iqtx.py fmtone.npy 45 1" > $S/eq_tx.log 2>&1 ) & T=$!
timeout 16 python3 - "$1" <<'EOP'
import sys,time; sys.path.insert(0,'scripts'); import rtxctl as R
l=R.Link(R.default_port(),None); t0=time.time(); last=None; n=0; worst=0
while time.time()-t0<12:
    a=time.time(); s=l.status(); worst=max(worst,time.time()-a); n+=1
    k={x:s[x] for x in s if any(w in x.lower() for w in ('heap','sq','cpu','load'))}
    if k!=last and (last is None or any(abs(k[x]-last[x])>400 or isinstance(k[x],bool) for x in k)): print(sys.argv[1],'%.1f'%(time.time()-t0),k); last=k
    time.sleep(.15)
print(sys.argv[1],n,'answers, slowest %.0f ms'%(worst*1000))
EOP
wait $T; tail -1 $S/eq_tx.log
