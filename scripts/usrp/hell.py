#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# hell.py WAV PNG: Feld Hell, 245 pixels/s, 14 a column, bottom to top; drawn twice, one above the other
import sys,wave,numpy as np
from PIL import Image
w=wave.open(sys.argv[1]); fs=w.getframerate(); x=np.frombuffer(w.readframes(w.getnframes()),'<i2').astype(float); x-=x.mean()
F=np.abs(np.fft.rfft(x*np.hanning(len(x)))); q=np.fft.rfftfreq(len(x),1/fs); m=(q>300)&(q<3000); f=q[np.argmax(F*m)]; print('tone %.0f Hz'%f)
z=x*np.exp(-2j*np.pi*f*np.arange(len(x))/fs); n=int(fs/245); e=np.abs(np.convolve(z,np.ones(n)/n,'same')); e/=np.percentile(e,98)
W=4; i=(np.arange(int(len(e)/fs*245*W))/245/W*fs).astype(int); p=e[i].clip(0,1); c=len(p)//(14*W); im=p[:c*14*W].reshape(c,14*W).T[::-1]
im=np.vstack([im,im]); a=Image.fromarray((255-im*255).astype('uint8')).resize((c*4,14*W*2)); a.save(sys.argv[2]); print(a.size)
