#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# dsync.py NPY..: DMR sync words anywhere in a capture, with their period
import sys,numpy as np
from scipy.signal import firwin,fftconvolve
def rrc():
    T=50.; t=np.arange(-200,201)/T; a=.2
    with np.errstate(all='ignore'): h=(np.sin(np.pi*t*(1-a))+4*a*t*np.cos(np.pi*t*(1+a)))/(np.pi*t*(1-(4*a*t)**2))
    h[200]=1-a+4*a/np.pi; bad=~np.isfinite(h); h[bad]=a/np.sqrt(2)*((1+2/np.pi)*np.sin(np.pi/4/a)+(1-2/np.pi)*np.cos(np.pi/4/a)); return h/h.sum()
def symof(h): b=[int(c) for c in bin(int(h,16))[2:].zfill(48)]; return np.array([{(0,1):3,(0,0):1,(1,0):-1,(1,1):-3}[(b[i],b[i+1])] for i in range(0,48,2)],float)
for n in sys.argv[1:]:
    x=np.load(n).astype(np.complex64); fs=240000; y=fftconvolve(x,firwin(201,9000,fs=fs),'same'); p=np.abs(y)**2; d=np.r_[0,np.angle(y[1:]*np.conj(y[:-1]))]*fs/2/np.pi; d[p<np.percentile(p,99)*.05]=0; d=fftconvolve(d,rrc(),'same'); r=[]
    for h,k in (('D5D7F77FD757','D'),('7F7D5DD57DFD','V')):
        w=symof(h); w-=w.mean(); L=len(d)-24*50; V=np.zeros(L); A=np.zeros(L); Q=np.zeros(L)
        for i in range(24): s=d[i*50:i*50+L]; V+=w[i]*s; A+=s; Q+=s*s
        c=V/np.sqrt(np.maximum(Q-A*A/24,24*200.**2)*(w@w))
        while c.max()>.9: j=int(c.argmax()); r.append((j/240,k,c[j],3*V[j]/(w@w))); c[max(0,j-3000):j+3000]=0
    r.sort(); print(n.split('/')[-1],' '.join('%s%.2f'%(k,c) for _,k,c,_ in r),'| gaps ms',[round(b[0]-a[0],1) for a,b in zip(r,r[1:])],'dev',[int(v[3]) for v in r][:4])
