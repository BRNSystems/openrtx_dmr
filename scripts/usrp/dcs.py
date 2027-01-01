#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
import numpy as np,sys
f=np.load(sys.argv[1]); fs=4000; F=np.fft.rfft(f); q=np.fft.rfftfreq(len(f),1/fs); F[q>220]=0; y=np.fft.irfft(F,len(f)); T=fs/134.4
def words(G):
    for c in range(512):
        d=c|0x800; r=d<<11
        for i in range(22,10,-1):
            if (r>>i)&1: r^=G<<(i-11)
        yield c,((r&0x7ff)<<12)|d
b=max((np.abs(y[(p+np.arange(int((len(y)-p)/T-1))*T).astype(int)]).mean(),p) for p in np.arange(0,T,T/16)); s=y[(b[1]+np.arange(int((len(y)-b[1])/T-1))*T).astype(int)]; bits=(s>0).astype(int)
o=[]
for G in (0xAE3,0xC75):
    for c,v in words(G):
        for inv in (0,1):
            a=np.array([((v>>i)&1)^inv for i in range(23)])
            for sh in range(23): o.append((round((np.resize(np.roll(a,sh),len(bits))==bits).mean(),3),'%03o'%c,'NI'[inv],hex(G)))
print('deviation about %.0f Hz, %d bits; best:'%(b[0],len(bits)),sorted(o)[-5:])
