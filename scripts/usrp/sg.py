#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
import sys,numpy as np, matplotlib; matplotlib.use('Agg'); import matplotlib.pyplot as plt
fig,ax=plt.subplots(len(sys.argv)-2,1,figsize=(13,4.2*(len(sys.argv)-2)),squeeze=False)
for a,f in zip(ax[:,0],sys.argv[2:]):
    x=np.load(f); n=1024; k=len(x)//n; s=np.fft.fftshift(np.abs(np.fft.fft(x[:k*n].reshape(k,n)*np.hanning(n),axis=1))**2,axes=1)
    d=10*np.log10(s+1e-15); m=np.median(d); a.imshow(d.T,aspect='auto',origin='lower',extent=[0,len(x)/240000,-120,120],vmin=m-3,vmax=m+22); a.set_title(f.split('/')[-1]+f' median {m:.1f} dB'); a.set_ylabel('kHz')
plt.tight_layout(); plt.savefig(sys.argv[1],dpi=75)
