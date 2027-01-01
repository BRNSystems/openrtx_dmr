#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
import numpy as np,sys
from scipy.signal import firwin
fs=240000
def load(f):
    x=np.load(f); x=np.convolve(x,firwin(401,8000,fs=fs),'same')
    p=np.convolve(np.abs(x)**2,np.ones(240)/240,'same'); on=p>p.max()/8
    r=np.flatnonzero(np.diff(np.r_[0,on.astype(int),0])).reshape(-1,2); a,b=r[np.argmax(r[:,1]-r[:,0])]
    q=np.angle(x[1:]*np.conj(x[:-1]))*fs/2/np.pi
    return np.convolve(q[a:b],firwin(121,3800,fs=fs),'same')
if __name__=="__main__":
  for f in sys.argv[1:]:
    q=load(f); q=q-np.convolve(q,np.ones(2400)/2400,'same')
    print(f)
    # preamble tone at 2400 Hz: phase against time
    t=np.arange(len(q))/fs; m=q*np.exp(-2j*np.pi*2400*t)
    k=1200; mm=np.array([m[i:i+k].mean() for i in range(0,len(m)-k,k)])
    print(" amp",(2*np.abs(mm)).round().astype(int)); ph=np.unwrap(np.angle(mm)); print(" ph",ph.round(2))
    g=[i for i in range(len(mm)) if 2*abs(mm[i])>2200]
    if len(g)>3:
        i=np.array(g); 
        s=np.polyfit(i*k/fs,ph[i],1)[0]/2/np.pi; print(" tone",2400+s,"Hz -> baud",2*(2400+s), (s/2400*1e6).round(),"ppm")
