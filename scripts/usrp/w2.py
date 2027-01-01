#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
import numpy as np, matplotlib; matplotlib.use('Agg'); import matplotlib.pyplot as plt
from scipy.signal import firwin
S=__import__('os').environ.get('USRP_WORK','build_logs/usrp')+'/'; fs=240000
f,a=plt.subplots(4,1,figsize=(18,13))
for ax,(n,t0,t1) in zip(a,[('t_ysf',0,2.3),('t_ysf',.72,1.12),('t_m17v',0,1.1),('t_m17',0,1.1)]):
    x=np.load(S+n+'.npy'); y=np.convolve(x,firwin(257,8000,fs=fs),'same'); d=np.angle(y[1:]*np.conj(y[:-1]))*fs/2/np.pi; p=np.abs(y[1:])**2
    on=np.flatnonzero(p>np.percentile(p,99.5)*.02)[0]; d=np.convolve(d,firwin(101,4000,fs=fs),'same')[on:][int(t0*fs):int(t1*fs)][::4]
    ax.plot(t0+np.arange(len(d))*4/fs,d,lw=.4); ax.set_title(n); ax.set_ylim(-5000,6500); ax.grid(1)
plt.tight_layout(); plt.savefig(S+'w2.png',dpi=60)
