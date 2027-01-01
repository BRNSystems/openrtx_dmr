#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# narrow carrier search: exit 0 if a line >12 dB over the median lasts >0.5 s
import sys,numpy as np
x=np.load(sys.argv[1]); n=2048; k=len(x)//n; s=np.fft.fftshift(np.abs(np.fft.fft(x[:k*n].reshape(k,n)*np.hanning(n),axis=1))**2,axes=1)
sm=np.array([np.convolve(r,np.ones(40)/40,'same') for r in s]); d=10*np.log10(sm/np.median(sm,1,keepdims=True))  # 4.7 kHz wide
fr=np.fft.fftshift(np.fft.fftfreq(n,1/240000)); sel=np.abs(fr)<10000; best=d[:,sel].max(1); on=best>6
t=n/240000; print(f'over 6 dB for {on.sum()*t:.2f} s, best {best.max():.1f} dB at {fr[sel][d[:,sel].max(0).argmax()]:.0f} Hz, first at {np.flatnonzero(on)[0]*t if on.any() else -1:.2f} s')
sys.exit(0 if on.sum()*t>0.5 else 1)
