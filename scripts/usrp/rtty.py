#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
import sys,numpy as np
from scipy.signal import resample_poly,firwin
x=np.load(sys.argv[1]); fs=240000; y=np.convolve(x,firwin(257,7500,fs=fs),'same'); on=np.abs(y)**2>1e-6; a,b=np.flatnonzero(on)[[0,-1]]
d=np.angle(y[a+1:b]*np.conj(y[a:b-1])); d=resample_poly(d-d.mean(),1,30); fs=8000; t=np.arange(len(d))/fs; w=np.ones(140)/140
e=lambda f: np.abs(np.convolve(d*np.exp(-2j*np.pi*f*t),w,'same'))
v=e(2125)-e(2295)
L="\0E\nA SIU\rDRJNFCKTZLWHYPQOBG\1MXV\2"; F="\0003\n- '87\r$4\a,!:(5\")2#6019?&\1./;\2"
for inv in (1,-1):
    s=v*inv>0; sp=fs/45.45; i=0; out=''; tab=L; bad=0
    while i<len(s)-8*sp:
        if s[i] or not s[i-1]: i+=1; continue
        if s[int(i+sp/2)]: i+=1; continue
        c=sum(int(s[int(i+sp*(1.5+k))])<<k for k in range(5)); bad+=not s[int(i+sp*6.6)]; ch=tab[c]
        if ch=='\1': tab=F
        elif ch=='\2': tab=L
        elif ch!='\0': out+=ch
        i=int(i+sp*6.8)
    print('mark low' if inv>0 else 'mark high',repr(out),'framing errors',bad)
