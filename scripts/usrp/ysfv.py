#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# ysfv.py NPY..: A and B words of the speech in a Fusion DN capture, bits that change between frames
import sys,numpy as np
from collections import Counter
from scipy.signal import firwin,fftconvolve
exec(open(__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/dsync.py').read().split('for n in sys.argv')[0])
W=[0x93,0xD7,0x51,0x21,0x9C,0x2F,0x6C,0xD0,0xEF,0x0F,0xF8,0x3D,0xF1]; WB=[(b>>(7-i))&1 for b in W for i in range(8)]
L={1:(0,1),0:(0,0),-1:(1,0),-2:(1,1)}
def words(n):
    x=np.load(n).astype(np.complex64); fs=240000; y=fftconvolve(x,firwin(201,7000,fs=fs),'same'); p=np.abs(y)**2; d=np.r_[0,np.angle(y[1:]*np.conj(y[:-1]))]*fs/2/np.pi; thr=np.percentile(p,99)*.05; d[p<thr]=0; d=fftconvolve(d,rrc(),'same')
    sb=[int(c) for c in bin(0xD471C9634D)[2:].zfill(40)]; w=np.array([{(0,1):3,(0,0):1,(1,0):-1,(1,1):-3}[tuple(sb[i:i+2])] for i in range(0,40,2)],float); w0=w-w.mean(); M=len(d)-20*50
    V=np.zeros(M);A=np.zeros(M);Q=np.zeros(M)
    for i in range(20): s=d[i*50:i*50+M]; V+=w0[i]*s; A+=s; Q+=s*s
    c=V/np.sqrt(np.maximum(Q-A*A/20,20*300.**2)*(w0@w0)); out=[]; bad=0
    J=[]
    while c.max()>.93: j=int(c.argmax()); J.append(j); c[max(0,j-12000):j+12000]=0
    J=sorted(J)
    for j in J[1:-1]:
        if j+480*50>len(d) or p[j+479*50]<thr: continue
        g,o=np.linalg.lstsq(np.vstack([w,np.ones(20)]).T,d[j:j+1000:50],rcond=None)[0]
        q=(d[j:j+24000:50][:480]-o)/g; sy=np.clip(np.floor(q/2),-2,1).astype(int); b=[t for s in sy for t in L[int(s)]]
        for k in range(5):
            v=b[240+144*k+40:240+144*k+144]; u=[v[i//26+4*(i%26)]^WB[i] for i in range(104)]
            t=[u[3*i:3*i+3] for i in range(27)]; bad+=sum(0<sum(z)<3 for z in t); m=[int(sum(z)>1) for z in t]; out.append((int(''.join(map(str,m[:12])),2),int(''.join(map(str,m[12:24])),2)))
    return len(J),out,bad
for n in sys.argv[1:]:
    s,o,bad=words(n)
    if len(o)<5: print(n.split('/')[-1],s,'syncs, too few'); continue
    o=o[5:]; f=lambda k:np.mean([bin(o[i][k]^o[i-1][k]).count('1') for i in range(1,len(o))])
    print(n.split('/')[-1],s,'syncs',len(o),'speech frames, triple errors',bad,'| changed bits frame to frame: A %.2f B %.2f (random 6)'%(f(0),f(1)),'| commonest A',Counter(hex(a) for a,_ in o).most_common(2),'B',Counter(hex(b) for _,b in o).most_common(3))
