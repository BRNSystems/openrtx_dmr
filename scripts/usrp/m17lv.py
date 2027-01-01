#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# symbol levels of M17 bursts in a 240 kHz capture, after the matched filter
import sys,numpy as np
x=np.load(sys.argv[1]); fs=240000; sps=50
def rrc(b=.5,span=8):
    t=np.arange(-span*sps,span*sps+1)/sps; h=np.zeros_like(t)
    for i,v in enumerate(t):
        if abs(v)<1e-9: h[i]=1-b+4*b/np.pi
        elif abs(abs(4*b*v)-1)<1e-9: h[i]=b/np.sqrt(2)*((1+2/np.pi)*np.sin(np.pi/4/b)+(1-2/np.pi)*np.cos(np.pi/4/b))
        else: h[i]=(np.sin(np.pi*v*(1-b))+4*b*v*np.cos(np.pi*v*(1+b)))/(np.pi*v*(1-(4*b*v)**2))
    return h/h.sum()
p=np.convolve(np.abs(x)**2,np.ones(480)/480,'same'); on=p>np.median(p)*30
d=np.diff(np.r_[0,on.astype(int),0]); st=np.flatnonzero(d==1); en=np.flatnonzero(d==-1)
for a,b in zip(st,en):
    if b-a<.15*fs: continue
    s=x[a:b]; h=np.sinc(np.arange(-60,61)/fs*2*7000)*np.hamming(121); s=np.convolve(s,h/h.sum(),'same')
    f=np.angle(s[1:]*s[:-1].conj())*fs/2/np.pi; g=np.convolve(f,rrc(),'same')
    k0=int(.215*fs); k1=len(g)-int(.03*fs); best=None
    for ph in range(sps):
        v=g[k0+ph:k1:sps]; q=np.percentile(v,[5,95]); c=q.mean(); A=(q[1]-q[0])/2
        # fit levels +-A, +-A/3 with least squares
        for _ in range(5):
            u=np.clip(np.round(((v-c)/A*3+3)/2),0,3)*2-3; M=np.c_[u/3,np.ones_like(u)]; (A,c),*_=np.linalg.lstsq(M,v,rcond=None)
        e=np.std(v-A*u/3-c)/A
        if best is None or e<best[0]: best=(e,A,c,ph,v,u)
    e,A,c,ph,v,u=best
    print(f't={a/fs:.2f}s {1000*(b-a)/fs:.0f} ms: outer {A:.0f} Hz, centre {c:.0f} Hz, error {100*e:.1f} % of outer; levels '+' '.join(f'{v[u==l].mean()-c:.0f}+-{v[u==l].std():.0f}' for l in (-3,-1,1,3)))
