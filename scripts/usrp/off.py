#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# off.py FILE.npy: offset and deviation of every transmission in a capture around 0 Hz
import sys,numpy as np
from scipy.signal import firwin,oaconvolve
fs=float(sys.argv[2]) if len(sys.argv)>2 else 240000.
x=np.load(sys.argv[1]); y=oaconvolve(x,firwin(201,15000,fs=fs),'same')
n=int(fs*.01); p=10*np.log10(np.abs(y[:len(y)//n*n].reshape(-1,n)**2).mean(1)+1e-12); on=p>np.median(p)+12
e=np.flatnonzero(np.diff(np.r_[0,on.astype(int),0])); print(len(x)/fs,'s')
for a,b in zip(e[::2],e[1::2]):
    if b-a<10: continue
    s=y[(a+2)*n:(b-2)*n]; f=np.angle(s[1:]*s[:-1].conj())*fs/2/np.pi; g=np.convolve(f,np.ones(9)/9,'same')
    print('%6.2f s %4d ms %5.1f dB offset %6.0f Hz dev 1%% %6.0f 99%% %6.0f rms %5.0f'%(a*.01,(b-a)*10,p[a+3:b-3].mean(),f.mean(),*np.percentile(g,[1,99]),g.std()))
