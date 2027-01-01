#!/bin/bash
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
. "$(dirname "$0")/env.sh"
ssh -o BatchMode=yes $USRP_HOST 'cd ~/openrtx-usrp; python3 - <<EOF
import numpy as np
x=np.load("dkreq.npy"); fs=240000; b=2400
p=np.abs(x[:len(x)//b*b].reshape(-1,b)).mean(1); th=max(p.max()/4,np.median(p)*2); on=np.where(p>th)[0]
print(len(x)/fs,"s peak",p.max(),"noise",np.median(p))
g=np.split(on,np.where(np.diff(on)>25)[0]+1); print([(round(float(i[0])*.01,2),round(float(i[-1])*.01+.01,2)) for i in g])
i=g[0]; y=x[max(0,(i[0]-3)*b):(i[-1]+4)*b]; e=np.abs(y)
gate=np.convolve((np.convolve(e,np.ones(240)/240,"same")>p.max()/3).astype(float),np.hanning(120)/np.hanning(120).sum(),"same")
np.save("rep_dkreq.npy",(y/p.max()*.5*gate).astype(np.complex64)); print("saved",len(y)/fs)
EOF'
