#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# ambechk.py NPY..: errors a receiver sees in the two Golay words of each DMR speech frame
import sys,numpy as np
from scipy.signal import firwin,fftconvolve
src=open(__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/dsync.py').read().split('for n in sys.argv')[0]; exec(src)
def g23(d):
    r=d<<11
    for i in range(22,10,-1):
        if r>>i&1: r^=0xC75<<(i-11)
    return d<<11|r
CW=np.array([g23(d) for d in range(4096)])
def near(w): e=np.array([bin(int(c)).count('1') for c in CW^w]); k=int(e.argmin()); return k,int(e[k])
def scr(a):
    s=a<<4; b=0
    for _ in range(23): s=(173*s+13849)&0xffff; b=b<<1|s>>15
    return b
A=[4*i for i in range(18)]+[1+4*i for i in range(6)]; B=[25+4*i for i in range(12)]+[2+4*i for i in range(11)]
L={1:(0,1),0:(0,0),-1:(1,0),-2:(1,1)}
for n in sys.argv[1:]:
    x=np.load(n).astype(np.complex64); fs=240000; y=fftconvolve(x,firwin(201,9000,fs=fs),'same'); p=np.abs(y)**2; d=np.r_[0,np.angle(y[1:]*np.conj(y[:-1]))]*fs/2/np.pi; d[p<np.percentile(p,99)*.05]=0; d=fftconvolve(d,rrc(),'same')
    w=symof('7F7D5DD57DFD'); w0=w-w.mean(); M=len(d)-24*50; V=np.zeros(M);AA=np.zeros(M);Q=np.zeros(M)
    for i in range(24): s=d[i*50:i*50+M]; V+=w0[i]*s; AA+=s; Q+=s*s
    c=V/np.sqrt(np.maximum(Q-AA*AA/24,24*200.**2)*(w0@w0)); J=[]
    while c.max()>.95: j=int(c.argmax()); J.append(j); c[max(0,j-3000):j+3000]=0
    ea=[];eb=[]
    for j in sorted(J):
        v=d[j:j+1200:50]; g,o=np.linalg.lstsq(np.vstack([w,np.ones(24)]).T,v,rcond=None)[0]
        for k in range(6):
            t=j-2700+k*14400
            if t<0 or t+6600>len(d) or p[t+3000]<np.percentile(p,99)*.3: continue
            q=(d[t:t+6600:50][:132]-o)/g; sy=np.clip(np.floor(q/2),-2,1).astype(int); bits=[b for i,s in enumerate(sy) if not 54<=i<78 for b in L[int(s)]]
            for f in range(3):
                r=bits[72*f:72*f+72]; a=int(''.join(str(r[i]) for i in A[:23]),2); b=int(''.join(str(r[i]) for i in B),2); da,x1=near(a); _,x2=near(b^scr(da)); ea.append(x1); eb.append(x2)
    print(n.split('/')[-1],len(ea),'speech frames; bit errors per frame: first word %.2f, second word %.2f (random is about 2.8)'%(np.mean(ea),np.mean(eb)) if ea else 'no voice')
