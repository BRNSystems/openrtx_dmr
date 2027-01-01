#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
import sys,numpy as np
F=sys.argv[1]; src=open(__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/dmrdec.py').read().replace("    print(line)\n","    B.append((name,lv,sym,st+s0)); \n")
B=[]; sys.argv=['x',F]; exec(src,globals())
E=np.array([l-s for _,l,s,_ in B]); print('bursts',len(B)); r=np.sqrt((E**2).mean(0))
print('rms error (levels are 2 apart) by symbol, first 14:',r[:14].round(2)); print('last 14:',r[-14:].round(2)); print('middle: median',np.median(r[14:-14]).round(3),'max',r[14:-14].max().round(2),'at',14+r[14:-14].argmax())
pw=np.abs(y)**2
for _,_,_,s_ in B[:3]:
    q=[pw[s_+50*k-25:s_+50*k+25].mean() for k in (-4,-3,-2,-1,0,1,2,3,4,8,60,124,127,128,129,130,131,132,133,134)]; print((10*np.log10(np.array(q)/q[10])).round(1))
