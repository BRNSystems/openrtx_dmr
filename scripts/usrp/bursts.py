#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# each burst of a capture: strongest tone below 300 Hz, its deviation, best DCS word
import numpy as np,sys
R=240000; x=np.load(sys.argv[1]); p=np.abs(x)**2; n=2400; e=p[:len(p)//n*n].reshape(-1,n).mean(1); on=e>e.max()/10; ed=np.flatnonzero(np.diff(np.r_[0,on.astype(int),0])); T=4000/134.4
def words():
    for c in range(512):
        d=c|0x800; r=d<<11
        for i in range(22,10,-1):
            if (r>>i)&1: r^=0xC75<<(i-11)
        yield c,((r&0x7ff)<<12)|d
W=[(c,v) for c,v in words()]; assert dict(W)[0o23]==0x763813
k=0
for a,b in zip(ed[::2],ed[1::2]):
    if b-a<30: continue
    y=x[(a+15)*n:(b-3)*n]; f=np.angle(y[1:]*np.conj(y[:-1]))*R/2/np.pi; f=f[:len(f)//60*60].reshape(-1,60).mean(1); f-=f.mean(); N=1<<17
    F=np.fft.rfft(f*np.hanning(len(f)),N); q=np.fft.rfftfreq(N,1/4000); m=(q>20)&(q<300); i=np.argmax(np.abs(F)*m)
    G=np.fft.rfft(f); g=np.fft.rfftfreq(len(f),1/4000); G[g>220]=0; z=np.fft.irfft(G,len(f)); o=max((np.abs(z[(h+np.arange(int((len(z)-h)/T-1))*T).astype(int)]).mean(),h) for h in np.arange(0,T,T/16)); s=(z[(o[1]+np.arange(int((len(z)-o[1])/T-1))*T).astype(int)]>0).astype(int)
    best=max(((np.resize(np.roll(np.array([((v>>j)&1)^inv for j in range(23)]),sh),len(s))==s).mean(),'%03o%s'%(c,'NI'[inv])) for c,v in W for inv in (0,1) for sh in range(23))
    print('burst %2d %.1f s: %.1f Hz dev %.0f, level %.0f Hz, code %s %.2f'%(k,(b-a)/100,q[i],4*abs(F[i])/len(f),o[0],best[1],best[0])); k+=1
