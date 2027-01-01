#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# occ.py CENTRE_MHZ: who is there? power per 12.5 kHz over 10 s, median and peak, dB
import sys,numpy as np
x=np.load("occ.npy"); fs=240000; n=2400; s=np.abs(np.fft.fftshift(np.fft.fft(x[:len(x)//n*n].reshape(-1,n)*np.hanning(n),axis=1),axes=1))**2; f=(np.arange(n)-n//2)*fs/n
for c in range(-100000,100001,12500):
    k=np.abs(f-c)<5000; p=10*np.log10(s[:,k].sum(1)); print("%.4f median %6.1f peak %6.1f"%(float(sys.argv[1])+c/1e6,np.median(p),p.max()))
m=s.mean(0); t=np.argsort(m)[-6:]; print("strongest bins",[(int(f[i]),round(10*np.log10(m[i]),1)) for i in t[::-1]])
