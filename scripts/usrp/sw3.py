#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# find DCS words in 1 s steps after a 100 ms gap; all codes, both polarities, both generators' orders
import numpy as np,sys
R=240000; x=np.load(sys.argv[1]); T=4000/134.4
p=(np.abs(x)**2); n=2400; e=p[:len(p)//n*n].reshape(-1,n).mean(1); st=np.flatnonzero(e>e.max()/10)[0]/100
f=np.angle(x[1:]*np.conj(x[:-1]))*R/2/np.pi; f=np.clip(f,-3000,3000); f=f[:len(f)//60*60].reshape(-1,60).mean(1)
def word(c):
    d=c|0x800; r=d<<11
    for i in range(22,10,-1):
        if (r>>i)&1: r^=0xC75<<(i-11)
    return ((r&0x7ff)<<12)|d
D=[]
for c in range(512):
    b=np.array([(word(c)>>i)&1 for i in range(23)])*2-1
    D.append((b,'%03o'%c)); D.append((b[::-1],'%03o reversed'%c))
for k in range(int(sys.argv[2])):
    t0=st+k*float(sys.argv[3])+.3; z=f[int(t0*4000):int((t0+.55)*4000)]; z=z-z.mean()
    F=np.fft.rfft(z); q=np.fft.rfftfreq(len(z),1/4000); F[q>250]=0; z=np.fft.irfft(F,len(z)); r=[]
    for o in np.arange(0,T,T/8):
        N=int((len(z)-o)/T); s=np.sign(z[(o+np.arange(N)*T).astype(int)])
        for b,name in D:
            for sh in range(23):
                r.append((abs(v:=(np.resize(np.roll(b,sh),N)*s).mean()),name+(' N' if v>0 else ' I')))
        if o>T*.9: break
    r.sort(reverse=True); names=[]
    for v,nm in r:
        if nm not in names: names.append(nm)
        if v<r[0][0]-.01 or len(names)>3: break
    print(k,'rms %.0f match %.2f'%(z.std(),r[0][0]),names)
