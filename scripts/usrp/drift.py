#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
import sys,re
src=open(__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/dmrdec.py').read()
src=src.replace("    print(line)\n","    B.append((name,lv,seg[idx]))\n")
import numpy as np, matplotlib; matplotlib.use('Agg'); import matplotlib.pyplot as plt
fig,ax=plt.subplots(3,2,figsize=(13,9))
for col,f in enumerate(sys.argv[2:4]):
    B=[]; sys.argv=['x',f] if False else [sys.argv[0],f]+sys.argv[2:]; exec(src,globals())
    for r,k in enumerate((0,1,5)):
        nm,lv,hz=B[k]; ax[r,col].plot(hz,'.-',lw=.4); ax[r,col].axvspan(54,78,alpha=.15); ax[r,col].grid(); ax[r,col].set_title(f'{f[-7:]} burst {k} {nm} Hz per symbol'); ax[r,col].set_ylim(-3000,6500)
plt.tight_layout(); plt.savefig(__import__('os').environ.get('USRP_WORK','build_logs/usrp')+'/'+'drift.png',dpi=70)
