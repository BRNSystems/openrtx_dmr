#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# low-frequency content of a capture in 25 ms steps, run-length by dominant kind
import numpy as np,sys
R=240000; x=np.load(sys.argv[1]); p=np.abs(x)**2; n=6000
e=p[:len(p)//n*n].reshape(-1,n).mean(1); f=np.angle(x[1:]*np.conj(x[:-1]))*R/2/np.pi
f=f[:len(f)//60*60].reshape(-1,60).mean(1)
F=np.fft.rfft(f); q=np.fft.rfftfreq(len(f),1/4000); F[q>300]=0; z=np.fft.irfft(F,len(f))
np.save('sweep_f.npy',z.astype('f4'))
w=600; h=200; hi=e.max()
out=[]
for i in range(0,len(z)-w,h):
    s=z[i:i+w]; s=s-s.mean(); on=e[min(i//100,len(e)-1)]>hi/10
    G=np.abs(np.fft.rfft(s*np.hanning(w),8192)); k=G.argmax()*4000/8192
    out.append('%.2f %s rms %.0f peak %.0f pure %.2f'%(i/4000,'on ' if on else 'off',s.std(),k,(G.max()*4/w/1.414)/(s.std()+1e-9)))
print('\n'.join(out))
