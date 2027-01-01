#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
import numpy as np
from scipy import signal as S
F=240000; rng=np.random.default_rng(1)
def biphase_phase(bits, rate=400., rise=150e-6, m=1.1):
    n=int(len(bits)/rate*F); t=np.arange(n)/F
    k=np.minimum((t*rate).astype(int),len(bits)-1); half=((t*rate)%1)>=0.5
    lv=np.where(half,-1,1)*(2*np.asarray(bits)[k]-1)
    lv=np.concatenate([np.zeros(int(.16*F)),lv,np.zeros(F//50)])
    r=int(rise*1.25*F); lv=np.convolve(lv,np.ones(r)/r,'same')   # 10-90 % linear
    return m*lv
def channel(ph, cn0, df, bw, lp, hp):
    x=np.exp(1j*(ph+2*np.pi*df*np.arange(len(ph))/F))
    s=np.sqrt(F/10**(cn0/10)/2)
    x=x+s*(rng.normal(size=len(x))+1j*rng.normal(size=len(x)))
    x=S.sosfilt(S.butter(4,bw/2,fs=F,output='sos'),x)
    f=np.angle(x[1:]*np.conj(x[:-1]))*F/2/np.pi
    f=S.sosfilt(S.butter(2,lp,fs=F,output='sos'),f)
    if hp: f=S.sosfilt(S.butter(1,hp,'high',fs=F,output='sos'),f)
    return f[::10]                      # 24 kHz
sync=[1]*15+[0,0,0,1,0,1,1,1,1]
def receive(f):
    c=np.cumsum(np.concatenate([[0],f])); box=lambda c,n:np.concatenate([np.zeros(n-1),c[n:]-c[:-n]])
    s30=box(c,30); d=box(np.cumsum(np.concatenate([[0],s30])),30)
    bias=box(c,480)*900/480; d=(d-bias)[::4]
    p=2*np.array(sync)-1; L=15
    corr=np.array([p@d[n-23*L:n+1:L] for n in range(23*L,len(d)-L*120)])+0
    n=23*L+int(np.argmax(np.abs(corr))); sgn=np.sign(corr[n-23*L])
    out=[];pos=float(n)
    for k in range(120):
        pos+=L; i=int(round(pos))
        if i+4>=len(d):break
        out.append(int(d[i]*sgn>0)); e=abs(d[i+4])-abs(d[i-4]); pos+=0.5*np.sign(e)*(abs(e)>.1*abs(d[i]))
    return out
if __name__=="__main__":
  print("C/N0 dBHz -> bit errors of 120 x 20 frames; FM: 25k, lp 5k / 3k, hp 0/20/50/100, offset 0/3k, rate +-1%")
  for cfg in [(25e3,5e3,0,0,400),(25e3,3e3,20,3000,400),(25e3,3e3,50,3000,404),(25e3,3e3,50,3000,396),(12.5e3,3e3,100,3000,400)]:
    row=[]
    for cn0 in (60,54,50,48,46,44):
      bad=0;lost=0
      for _ in range(20):
        b=list(rng.integers(0,2,120)); o=receive(channel(biphase_phase(sync+b,cfg[4]),cn0,cfg[3],cfg[0],cfg[1],cfg[2]))
        e=sum(x!=y for x,y in zip(o,b)); lost+= e>4; bad+=e
      row.append(f"{cn0}:{bad}/{lost}lost")
    print(cfg,row)
