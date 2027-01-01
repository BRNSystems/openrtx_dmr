#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
import numpy as np, matplotlib; matplotlib.use('Agg'); import matplotlib.pyplot as plt
from scipy.signal import firwin
S=__import__('os').environ.get('USRP_WORK','build_logs/usrp')+'/'; fs=240000
rows=[('t_ysf',.05),('t_ysf',.60),('t_ysf',.70),('t_ysf',1.5),('t_m17v',.3),('t_m17v',.9),('t_m17',.3)]
f,a=plt.subplots(len(rows),1,figsize=(17,17))
for ax,(n,t) in zip(a,rows):
    x=np.load(S+n+'.npy'); y=np.convolve(x,firwin(257,8000,fs=fs),'same'); d=np.angle(y[1:]*np.conj(y[:-1]))*fs/2/np.pi; p=np.abs(y[1:])**2
    on=np.flatnonzero(p>np.percentile(p,99.5)*.02)[0]; d=np.convolve(d,firwin(101,4000,fs=fs),'same')[on:]
    k=int(t*fs); z=d[k:k+int(.06*fs)]; ax.plot(np.arange(len(z))/fs*1000,z,lw=.8); ax.set_title('%s +%.2f s'%(n,t),fontsize=9); ax.grid(1); ax.set_ylim(-3500,5500)
plt.tight_layout(); plt.savefig(S+'wave.png',dpi=65)
