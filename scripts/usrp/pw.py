#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
import sys,numpy as np
from scipy.signal import firwin,lfilter
x=np.load(sys.argv[1]).astype(np.complex64); fs=240000
f=np.fft.fftshift(np.abs(np.fft.fft(x[:len(x)//4096*4096].reshape(-1,4096)*np.hanning(4096),axis=1))**2,axes=1)
fr=np.fft.fftshift(np.fft.fftfreq(4096,1/fs)); med=np.median(f,0); mx=f.max(0)
sel=np.abs(fr)<12500; print('strongest within 12.5 kHz at',fr[sel][mx[sel].argmax()].round(),'Hz; elsewhere at',fr[~sel][mx[~sel].argmax()].round())
y=lfilter(firwin(257,6250,fs=fs),1,x)
b=int(fs*.01); p=10*np.log10(np.mean(np.abs(y[:len(y)//b*b].reshape(-1,b))**2,1)+1e-15); m=np.median(p)
print('channel floor',m.round(1),'dBFS'); on=p>m+6; e=np.flatnonzero(np.diff(np.r_[0,on.astype(int),0]))
for a,z in zip(e[::2],e[1::2]): print(f'{a*.01:.2f}-{z*.01:.2f} s  +{p[a:z].max()-m:.1f} dB')
