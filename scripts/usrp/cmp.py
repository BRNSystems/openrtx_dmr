#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
import numpy as np,sys
from scipy.signal import firwin
fs=240000
def rrc(b=.5,sps=50,span=8):
    t=np.arange(-span*sps//2,span*sps//2+1)/sps; h=np.zeros(len(t))
    for i,x in enumerate(t):
        if x==0: h[i]=1-b+4*b/np.pi
        elif abs(abs(4*b*x)-1)<1e-9: h[i]=b/np.sqrt(2)*((1+2/np.pi)*np.sin(np.pi/4/b)+(1-2/np.pi)*np.cos(np.pi/4/b))
        else: h[i]=(np.sin(np.pi*x*(1-b))+4*b*x*np.cos(np.pi*x*(1+b)))/(np.pi*x*(1-(4*b*x)**2))
    return h/h.sum()
def symbols(f):
    x=np.load(f); x=np.convolve(x,firwin(401,8000,fs=fs),'same')
    p=np.convolve(np.abs(x)**2,np.ones(240)/240,'same'); on=p>p.max()/8
    r=np.flatnonzero(np.diff(np.r_[0,on.astype(int),0])).reshape(-1,2); a,b=r[np.argmax(r[:,1]-r[:,0])]
    q=np.angle(x[1:]*np.conj(x[:-1]))*fs/2/np.pi
    q=q[a:b]; m=np.convolve(q,rrc(),'same')
    # LSF sync: +3+3+3+3-3-3+3-3
    w=np.repeat([3,3,3,3,-3,-3,3,-3],1); best=None
    for i in range(len(m)-50*200):
        s=m[i:i+400:50]; 
        d=s-s.mean(); c=(d*(w-w.mean())).sum()/np.sqrt((d**2).sum()*((w-w.mean())**2).sum()+1e-9)
        if best is None or c>best[0]: best=(c,i,np.polyfit(w,s,1))
    c,i,(g,o)=best
    s=(m[i::50]-o)/g; raw=(q[i::50]-o)
    print("corr",round(c,3),"at ms",i/240,"gain Hz/unit",round(g),"offs",round(o),"ms on",(b-a)/240)
    return s,raw
if __name__=="__main__":
    s,raw=symbols(sys.argv[1]); s=s[8:8+184]; raw=raw[8:8+184]
    d=np.where(s>2,1,np.where(s>0,0,np.where(s>-2,2,3)))
    hx="".join(l.split()[-1] for l in open(sys.argv[2]) if "DIGI RAW" in l and "SYNC" not in l)
    bs=bytes.fromhex(hx); r=[(b>>k)&3 for b in bs for k in(6,4,2,0)]
    for sh in range(-3,4):
        n=[(d[i],r[i+sh]) for i in range(184) if 0<=i+sh<len(r)]; print(sh,sum(a==b for a,b in n),len(n))
    lv={1:3,0:1,2:-1,3:-3}
    M=np.zeros((4,4),int); o=[1,0,2,3]
    for a,b in zip(d,r): M[o.index(a),o.index(b)]+=1
    print("rows true +3 +1 -1 -3, columns got\n",M)
    print("true"," ".join("%2d"%lv[v] for v in d[:60])); print("got "," ".join("%2d"%lv[v] for v in r[:60])); print("raw kHz"," ".join("%.1f"%(v/1000) for v in raw[:60]))
