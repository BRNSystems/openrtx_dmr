#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
import sys,wave,numpy as np
w=wave.open(sys.argv[1]); fs=w.getframerate(); x=np.frombuffer(w.readframes(w.getnframes()),'<i2').astype(float)[int(fs*.4):int(fs*1.8)]
x=x-x.mean(); N=1<<19; F=np.fft.rfft(x*np.hanning(len(x)),N); q=np.fft.rfftfreq(N,1/fs); b=(q>40)&(q<300); k=np.argmax(np.abs(F)*b); print('strongest below 300 Hz: %.2f Hz, level %.0f of 32768'%(q[k],2*np.abs(F[k])/len(x)*2))
F=np.fft.rfft(x); q=np.fft.rfftfreq(len(x),1/fs); F[q>200]=0; y=np.fft.irfft(F,len(x)); T=fs/134.4
def par(c):
    d=c|0x800; r=d
    for i in range(12):
        if (r>>i)&1: r^=0xC75<<i if 0 else 0
    return None
G=0xAE3
def word(c):
    d=c|(4<<9); r=d<<11
    for i in range(22,10,-1):
        if (r>>i)&1: r^=G<<(i-11)
    return (r&0x7ff)<<12|d
best=None
for ph in np.arange(0,T,T/8):
    s=y[(ph+T/2+np.arange(int((len(y)-ph)/T-1))*T).astype(int)]; o=np.abs(s).mean()
    if best is None or o>best[0]: best=(o,(s>0).astype(int))
B=best[1]; res=[]
for G in (0xAE3,0xC75):
  for c in range(512):
    for inv in (0,1):
        v=word(c); a=np.array([((v>>i)&1)^inv for i in range(23)])
        for sh in range(23): m=(np.resize(np.roll(a,sh),len(B))==B).mean(); res.append((m,'%03o%s'%(c,'NI'[inv]),hex(G)))
print('best DCS words:',sorted(res)[-4:])
