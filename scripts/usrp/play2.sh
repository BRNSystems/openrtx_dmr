#!/bin/bash
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# play2.sh NAME KEEP LISTEN: replay, measure what comes back (10 ms power over -40 dBFS)
. "$(dirname "$0")/env.sh"
ssh -o BatchMode=yes $USRP_HOST "cd openrtx-usrp; B210_WAIT=60 timeout 90 ./b210-run openrtx python3 txrxiq.py $1.npy 433.5 $2 $3 ans.npy 2>&1 | grep -v INFO | tail -1; python3 - <<'P'
import numpy as np
x=np.load('ans.npy');p=(abs(x[:len(x)//2400*2400])**2).reshape(-1,2400).mean(1);on=10*np.log10(p+1e-20)>-40
e=np.flatnonzero(np.diff(np.r_[0,on.astype(int),0]));print('answers:',['%.2f s +%d ms'%(a/100,(b-a)*10) for a,b in zip(e[::2],e[1::2])])
P"
