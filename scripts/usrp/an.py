#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
import sys,numpy as np
from scipy.signal import firwin,fftconvolve
for n in sys.argv[1:]:
    x=np.load(n).astype(np.complex64); fs=240000; y=fftconvolve(x,firwin(201,9000,fs=fs),'same'); p=np.abs(y)**2; on=np.flatnonzero(p>np.percentile(p,99.5)*.1); a,b=on[0]+2400,on[-1]-2400; d=np.angle(y[a+1:b]*np.conj(y[a:b-1]))*fs/2/np.pi; d=fftconvolve(d,firwin(401,4000,fs=fs),'same')[1000:-1000]; X=np.abs(np.fft.rfft((d-d.mean())*np.hanning(len(d)))); f=np.fft.rfftfreq(len(d),1/fs); t=[]
    for _ in range(4): k=X.argmax(); t.append(round(f[k])); X[np.abs(f-f[k])<40]=0
    print(n,'%.2f s offset %d Hz, deviation +%d/%d Hz, tones'%((b-a)/fs,d.mean(),np.percentile(d,99.5)-d.mean(),np.percentile(d,.5)-d.mean()),t)
