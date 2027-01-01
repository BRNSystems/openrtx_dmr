#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
import numpy as np,wave
from PIL import Image
S=__import__('os').environ.get('USRP_WORK','build_logs/usrp')+'/'; fs=48000
def wav(n,seg,amp=.8):
    e=np.cumsum([d for _,d in seg]); f=np.zeros(int(round(e[-1]*fs))); a=0
    for (q,_),t in zip(seg,e): b=int(round(t*fs)); f[a:b]=q; a=b
    x=np.where(f>0,np.sin(2*np.pi*np.cumsum(f)/fs),0)*amp
    w=wave.open(S+n,'wb'); w.setnchannels(1); w.setsampwidth(2); w.setframerate(fs); w.writeframes((x*32767).astype('<i2').tobytes()); print(n,len(x)/fs)
im=np.asarray(Image.open(S+'r36src.bmp').convert('YCbCr').resize((320,240)),float); F=lambda v:1500+v*800/255
s=[(0,.3),(1900,.3),(1200,.01),(1900,.3),(1200,.03)]+[(1100 if (8>>i)&1 else 1300,.03) for i in range(7)]+[(1100,.03),(1200,.03)]
for l in range(240):
    s+=[(1200,.009),(1500,.003)]+[(F(v),.088/320) for v in im[l,:,0]]
    e=l%2==0; c=im[l//2*2:l//2*2+2,:,2 if e else 1].mean(0).reshape(160,2).mean(1)
    s+=[(1500 if e else 2300,.0045),(1900,.0015)]+[(F(v),.044/160) for v in c]
wav('tx_r36.wav',s+[(0,.3)])
def same(t):
    o=[]
    for b in b'\xab'*16+t.encode():
        for i in range(8): o.append((6250/3 if (b>>i)&1 else 1562.5,1/520.8333))
    return o
s=[(0,.5)]
for t in ('ZCZC-WXR-RWT-048453+0015-3651900-TESTONLY-','NNNN'):
    for _ in range(3): s+=same(t)+[(0,1.0)]
wav('tx_same.wav',s,.6)
