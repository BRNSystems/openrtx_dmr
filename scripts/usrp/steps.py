#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
import sys,numpy as np
from scipy.signal import firwin,fftconvolve
x=np.load(sys.argv[1]); fs=240000; y=fftconvolve(x,firwin(201,12000,fs=fs),"same"); p=np.abs(y)**2; b=9600; P=p[:len(p)//b*b].reshape(-1,b).mean(1); d=np.r_[0,np.angle(y[1:]*np.conj(y[:-1]))]*fs/2/np.pi; o=[]; D=[]
T=[1981,1124,1197,1275,1358,1446,1540,1640,1747,1860,2110]
for k in np.flatnonzero(P>P.max()*.1): s=d[k*b:k*b+b]; dc=s.mean(); X=np.abs(np.fft.rfft((s-dc)*np.hanning(b),1<<16)); f=np.fft.rfftfreq(1<<16,1/fs)[X.argmax()]; j=int(np.argmin([abs(f-t) for t in T])); D.append(dc); o.append(("%d"%j if j<10 else "R") if abs(f-T[j])<12 and s.std()>300 else ".")
print("40 ms steps:","".join(o),"offset",round(np.median(D)))
