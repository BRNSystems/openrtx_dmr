#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
import sys,wave,numpy as np
w=wave.open(sys.argv[1]); fs=w.getframerate(); x=np.frombuffer(w.readframes(w.getnframes()),'<i2').astype(float)
N=int(.02*fs); E=[]
for i in range(len(x)//N):
    s=x[i*N:(i+1)*N]; E.append(s.std())
E=np.array(E); noise=np.percentile(E,98); on=E<noise*.45; ch=np.flatnonzero(np.diff(np.r_[0,on.astype(int),0]))
for a,b in zip(ch[::2],ch[1::2]):
    if b-a<30: continue
    out=[]
    for i in range(max(a,b-45),b):
        s=x[i*N-N//2:i*N+N+N//2]*np.hanning(2*N); X=np.abs(np.fft.rfft(s,8*N)); f=np.fft.rfftfreq(8*N,1/fs); m=f>300; k=np.argmax(X*m); out.append(int(round(f[k],-1)) if X[k]>noise*N*.03 else 0)
    # sub-audio level per 100 ms
    seg=x[a*N:b*N]; t=np.arange(len(seg))/fs; q=seg*np.exp(-2j*np.pi*88.5*t); M=int(.1*fs); c=[int(abs(q[k*M:(k+1)*M].mean())*2) for k in range(len(q)//M)]
    r=[]; 
    for v in out:
        if not r or abs(r[-1][0]-v)>30: r.append([v,1])
        else: r[-1][1]+=1
    print('%.2f-%.2f s'%(a*.02,b*.02),'tones Hz x ms:',[(v,n*20) for v,n in r],'| 88.5 Hz per 100 ms:',c[-8:])
