#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
import numpy as np
z=np.load(__import__('os').environ.get('USRP_WORK','build_logs/usrp')+'/'+'sweep_f.npy').astype(float); T=4000/134.4
def word(c):
    d=c|0x800; r=d<<11
    for i in range(22,10,-1):
        if (r>>i)&1: r^=0xC75<<(i-11)
    return ((r&0x7ff)<<12)|d
P=[]
for c in range(512):
    b=np.array([(word(c)>>i)&1 for i in range(23)])
    for sh in range(23): P.append(np.r_[np.roll(b,sh),np.roll(b,sh),np.roll(b,sh)][:44]*2-1)
P=np.array(P)
for i in range(28):
    a=int((1.0+.5*i+.17)*4000); best=(0,)
    for o in range(0,30,3):
        n=int((0.33*4000)/T); v=z[(a+o+np.arange(n)*T).astype(int)]; v=v-v.mean(); s=np.sign(v)
        m=P[:,:n]@s/n; j=np.abs(m).argmax()
        if abs(m[j])>best[0]: best=(abs(m[j]),'%03o%s'%(j//23,'N' if m[j]>0 else 'I'))
    print(i,best[1],'%.2f'%best[0],end='; ')
