#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# symbols of a voice call: bursts without a sync use the timing and levels of the last one with a sync
import sys,numpy as np
F,O=sys.argv[1:3]; src=open(__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/dmrdec.py').read()
src=src.replace("    print(line)\n","    B.append((s0,c,s0+idx[0]-(4800 if min(early,late)<0 else 0),g,o)); \n")
B=[]; sys.argv=['x',F]; exec(src,globals())
good=[b_ for b_ in B if b_[1]>.98]; t0=good[0][2]; T_=[];S_=[];E_=[]
for s0,c,a,g,o in B:
    r=min(good,key=lambda q:abs(q[0]-s0)); k=round((s0-r[0])/14400); a=r[2]+k*14400
    lv=(d[(a+50*np.arange(132)).astype(int)]-r[4])/r[3]; sy=np.clip(2*np.round((lv-1)/2)+1,-3,3).astype(int)
    T_.append(round((a-t0)/14400)*.06); S_.append(sy); E_.append(np.sqrt(np.mean((lv-sy)**2))*100/3)
np.savez(O,t=np.array(T_),s=np.array(S_)); print(len(T_),'bursts, symbol error % max',max(E_[1:]).round(1),'all',np.round(E_,1))
