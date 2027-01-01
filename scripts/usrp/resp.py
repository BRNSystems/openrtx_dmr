#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Response of the TX path: spectrum of the discriminator over an ideal one
import numpy as np,sys
from scipy.signal import firwin,welch
S=__import__('os').environ.get('USRP_WORK','build_logs/usrp')+'/'; fs=240000
def disc(x,skip,cut=True):
    y=np.convolve(x,firwin(257,10000,fs=fs),'same'); d=np.angle(y[1:]*np.conj(y[:-1]))*fs/2/np.pi
    if cut:
        p=np.abs(y[1:])**2; on=np.flatnonzero(p>np.percentile(p,99)*.05); d=d[on[0]:on[-1]]
    return d[int(skip*fs):-int(.08*fs)]
def psd(d):
    f,P=welch(d-d.mean(),fs/8 if 0 else fs,nperseg=4800); return f,P
ref=disc(np.load(S+'m17v_iq.npy'),.2); f,R=psd(ref)
R/=1
print('ideal pct1/99 %+.0f %+.0f'%tuple(np.percentile(ref-np.median(ref),[1,99])))
B=[(50,150),(150,300),(300,500),(500,800),(800,1100),(1100,1400),(1400,1700),(1700,2000),(2000,2300),(2300,2600)]
print('Hz        ',*['%5d'%((a+b)/2) for a,b in B])
for n in sys.argv[1:]:
    d=disc(np.load(S+n+'.npy'),.3); f,P=psd(d); print('%-10s'%n,*['%5.1f'%(10*np.log10(P[(f>=a)&(f<b)].mean()/R[(f>=a)&(f<b)].mean())) for a,b in B],' pct1/99 %+.0f %+.0f'%tuple(np.percentile(d-np.median(d),[1,99])))
