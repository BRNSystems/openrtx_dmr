#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
import numpy as np,sys
R=240000
x=np.load(sys.argv[1]); p=np.abs(x)**2; n=2400; e=p[:len(p)//n*n].reshape(-1,n).mean(1); on=np.where(e>e.max()/10)[0]; a,b=on[0]*n+R*3//10,on[-1]*n-R//10; x=x[a:b]
f=np.angle(x[1:]*np.conj(x[:-1]))*R/2/np.pi; f=f[:len(f)//60*60].reshape(-1,60).mean(1); fs=R/60; f-=f.mean()
F=np.fft.rfft(f*np.hanning(len(f)),1<<18); q=np.fft.rfftfreq(1<<18,1/fs); m=(q>30)&(q<300); k=np.argmax(np.abs(F)*m); print('%.1f s; strongest %.2f Hz, deviation %.0f Hz'%(len(f)/fs,q[k],4*np.abs(F[k])/len(f)))
np.save(sys.argv[1]+'.f.npy',f.astype('f4'))
