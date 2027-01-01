#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# mdc.py WAV: MDC1200 decoder from docs/specs/msk-id.md
import sys,wave,numpy as np
w=wave.open(sys.argv[1]); fs=w.getframerate(); x=np.frombuffer(w.readframes(w.getnframes()),'<i2').astype(float)
T=fs/1200; n=int(T); t=np.arange(n)/fs; out=set()
def en(f): 
    c=np.convolve(x,np.exp(2j*np.pi*f*t)[::1],'valid'); return np.abs(c)
d=en(1800)-en(1200); sync=[(0x07092A446F>>i)&1 for i in range(39,-1,-1)]
for ph in np.arange(0,T,T/8):
    i=(ph+np.arange(int((len(d)-ph)/T-1))*T).astype(int); dif=(d[i]>0).astype(int); b=np.cumsum(dif)%2
    for inv in (0,1):
        v=b^inv; c=np.correlate(v*2-1,np.array(sync)*2-1,'valid')
        for p in np.where(c>=36)[0]:
            r=v[p+40:p+152]
            if len(r)<112: continue
            q=[r[(k%7)*16+k//7] for k in range(112)]; B=[sum(q[8*j+m]<<m for m in range(8)) for j in range(14)]
            crc=0
            for by in B[:4]:
                crc^=by
                for _ in range(8): crc=(crc>>1)^0x8408 if crc&1 else crc>>1
            crc^=0xffff; out.add(('op %02x arg %02x id %02X%02X'%tuple(B[:4]),'crc ok' if crc==B[4]|B[5]<<8 else 'crc bad','%.1f s'%(p/1200)))
print(out or 'no MDC1200')
