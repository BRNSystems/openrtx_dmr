#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Weak 0.42 s burst in a 10 kHz channel: energy of a sliding window, normalised by the wideband noise, vs other channels
import sys,numpy as np
for f in sys.argv[1:]:
    x=np.load(f); n=960; k=len(x)//n; s=np.abs(np.fft.fftshift(np.fft.fft(x[:k*n].reshape(k,n)*np.hanning(n),axis=1),axes=1))**2
    s/=np.median(s,1,keepdims=True); s/=np.median(s,0,keepdims=True); fr=(np.arange(n)-n//2)*250.
    w=105; c=np.array([[s[:,(fr>=q-4000)&(fr<=q+4000)].mean(1)] for q in range(-95000,95001,5000)])[:,0]
    m=np.apply_along_axis(lambda v:np.convolve(v,np.ones(w)/w,'valid'),1,c); z=(m-np.median(m))/(1.4826*np.median(np.abs(m-np.median(m))))
    i=np.unravel_index(z.argmax(),z.shape); near=z[18:21]; j=np.unravel_index(near.argmax(),near.shape)
    print(f.split('/')[-1],f'anywhere: z={z.max():.1f} at {-95+5*i[0]} kHz {i[1]*.004:.2f} s | within 5 kHz of the carrier: z={near.max():.1f} at {j[1]*.004:.2f} s')
