#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# instantaneous frequency at the start of each transmission of a 240 kHz capture
import sys,numpy as np
x=np.load(sys.argv[1]); fs=240000
p=np.convolve(np.abs(x)**2,np.ones(480)/480,'same'); on=p>10**(-2.2)*0+np.median(p)*30
e=np.flatnonzero(np.diff(on.astype(int))==1)
last=-1e9
for i in e:
    if i-last<fs: continue
    last=i; seg=x[i:i+int(.6*fs)]
    h=np.sinc(np.arange(-60,61)/fs*2*9000)*np.hamming(121); h/=h.sum()
    s=np.convolve(seg,h,'same'); f=np.angle(s[1:]*s[:-1].conj())*fs/2/np.pi
    ref=np.median(f[int(.3*fs):])
    w=int(fs*.01); m=[f[k:k+w] for k in range(0,int(.4*fs),w)]
    print(f't={i/fs:.2f}s ref {ref:.0f} Hz')
    print(' centre',' '.join(f'{(np.percentile(a,90)+np.percentile(a,10))/2-ref:.0f}' for a in m))
    print(' swing ',' '.join(f'{(np.percentile(a,90)-np.percentile(a,10))/2:.0f}' for a in m))
