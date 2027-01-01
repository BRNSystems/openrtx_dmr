#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
import sys,numpy as np
from scipy.signal import firwin,fftconvolve
for n in sys.argv[1:]:
    x=np.load(n).astype(np.complex64); fs=240000; y=fftconvolve(x,firwin(201,12000,fs=fs),'same'); p=np.abs(y)**2; b=2400; P=p[:len(p)//b*b].reshape(-1,b).mean(1); on=np.flatnonzero(P>P.max()*.02)[0]; d=np.r_[0,np.angle(y[1:]*np.conj(y[:-1]))]*fs/2/np.pi; d=fftconvolve(d,firwin(401,4000,fs=fs),'same'); o=[]
    for k in range(on-1,on+30):
        s=d[k*b:k*b+b]; dc=s.mean(); s=s-dc; X=np.abs(np.fft.rfft(s*np.hanning(b),1<<15)); f=np.fft.rfftfreq(1<<15,1/fs); o.append('%d:%d/%d'%(f[X.argmax()],s.std(),dc))
    print(n,'carrier at %d ms;'%(on*10),' '.join(o))
