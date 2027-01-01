#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
import numpy as np; import sys; sys.argv=['x']; exec(open(__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/resp.py').read())
x=np.load(S+(__import__('os').environ.get('F','grid'))+'.npy'); p=np.convolve(np.abs(np.convolve(x,firwin(129,12000,fs=fs),'same'))**2,np.ones(2400)/2400,'same'); on=p>np.percentile(p,98)*.1
e=np.flatnonzero(np.diff(on.astype(int))); 
if on[0]: e=e[1:]
for a,b in zip(e[::2],e[1::2]):
    if b-a<.6*fs: continue
    d=disc(x[a:b],.3,False); f,P=psd(d); print('%5.1f s %4.2f'%(a/fs,(b-a)/fs),*['%5.1f'%(10*np.log10(P[(f>=u)&(f<v)].mean()/R[(f>=u)&(f<v)].mean())) for u,v in B],' pct %+.0f %+.0f'%tuple(np.percentile(d-np.median(d),[1,99])))
