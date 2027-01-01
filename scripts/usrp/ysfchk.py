#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
import numpy as np,sys
from scipy.signal import firwin
x=np.load(sys.argv[1]); fs=240000; N=50
y=np.convolve(x,firwin(257,7000,fs=fs),'same'); d=np.angle(y[1:]*np.conj(y[:-1]))*fs/2/np.pi
p=np.abs(y[1:])**2; on=np.flatnonzero(p>np.percentile(p,99.5)*.02); a,b=on[0],on[-1]; d=d[a:b]; d-=np.median(d)
# RRC 0.2
t=np.arange(-8*N,8*N+1)/N; B=.2
with np.errstate(all='ignore'):
    h=(np.sin(np.pi*t*(1-B))+4*B*t*np.cos(np.pi*t*(1+B)))/(np.pi*t*(1-(4*B*t)**2))
h[8*N]=1-B+4*B/np.pi; bad=~np.isfinite(h); h[bad]=B/np.sqrt(2)*((1+2/np.pi)*np.sin(np.pi/4/B)+(1-2/np.pi)*np.cos(np.pi/4/B)); h/=N
m=np.convolve(d,h,'same')
bits=[int(c) for c in bin(0xD471C9634D)[2:].zfill(40)]; sy=np.array([{(0,1):3,(0,0):1,(1,0):-1,(1,1):-3}[tuple(bits[i:i+2])] for i in range(0,40,2)])
c=np.zeros(len(m)-20*N)
E=np.zeros_like(c)
for i,s in enumerate(sy): seg=m[i*N:i*N+len(c)]; c+=s*seg; E+=seg*seg
r=c/np.sqrt(E*(sy**2).sum()+1e-9); pk=[]
q=np.abs(r)
while q.max()>.85:
    k=int(q.argmax()); pk.append((k/fs*1000,r[k],c[k]/(sy**2).sum()*3)); q[max(0,k-9600):k+9600]=0
pk.sort(); print(len(pk),'syncs; spacing ms',np.round(np.diff([v[0] for v in pk]),2)); print('corr',[round(v[1],2) for v in pk]); print('outer deviation Hz',[int(v[2]) for v in pk])
