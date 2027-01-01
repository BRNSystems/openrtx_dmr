#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# dmr_iq_decode.py CAPTURE.npy: the DMR bursts of a 240 kHz IQ capture.
# Recovered from a test session as it was: a tool for the bench, not tidied.
# Decode MS-sourced DMR bursts from an IQ capture (ETSI TS 102 361-1): sync, slot type, BPTC(196,96), header/LC IDs
import sys,numpy as np
from scipy.signal import firwin,lfilter,resample_poly
x=np.load(sys.argv[1]).astype(np.complex64); fs=240000
SY={'D5D7F77FD757':'MS data','7F7D5DD57DFD':'MS voice'}
y=np.convolve(x,firwin(201,7000,fs=fs),'same'); p=np.abs(y)**2; b=240
q=p[:len(p)//b*b].reshape(-1,b).mean(1); on=q>q.max()*0.05; e=np.flatnonzero(np.diff(np.r_[0,on.astype(int),0]))
d=np.angle(y[1:]*np.conj(y[:-1]))*fs/2/np.pi; d=np.convolve(d,np.ones(30)/30,'same')
def di(sym): # dibit -> levels: 01 +3, 00 +1, 10 -1, 11 -3
    return {3:(0,1),1:(0,0),-1:(1,0),-3:(1,1)}[sym]
def symof(h): 
    bits=[int(c) for c in bin(int(h,16))[2:].zfill(48)]; return np.array([{(0,1):3,(0,0):1,(1,0):-1,(1,1):-3}[(bits[i],bits[i+1])] for i in range(0,48,2)])
def bptc(info):
    r=[info[(i*181)%196] for i in range(196)]; m=[r[1+15*k:16+15*k] for k in range(13)]
    ok=all((sum(m[k][j] for j in t)%2)==0 for k in range(9) for t in ([0,1,2,3,5,7,8,11],[1,2,3,4,6,8,9,12],[2,3,4,5,7,9,10,13],[0,1,2,4,6,7,10,14]))
    out=m[0][3:11]
    for k in range(1,9): out=out+m[k][:11]
    v=int(''.join(map(str,out)),2).to_bytes(12,'big'); return ok,v
T={1:'voice LC header',2:'terminator LC',3:'CSBK',6:'data header',7:'rate 1/2 data',8:'rate 3/4',9:'idle',10:'rate 1'}
n=0
for a,z in zip(e[::2],e[1::2]):
    if not 20<z-a<36: print('odd burst',z-a,'ms'); continue
    s0,s1=a*b,z*b; best=(0,)
    seg=d[s0:s1]
    for h,name in SY.items():
        w=symof(h).astype(float)
        for t in range(20*50,len(seg)-24*50-10):
            v=seg[t:t+24*50:50]; vc=v-v.mean(); c=(vc@(w-w.mean()))/(np.linalg.norm(vc)*np.linalg.norm(w-w.mean())+1e-9)
            if c>best[0]: best=(c,t,name,w)
    c,t,name,w=best; A=np.vstack([w,np.ones(24)]).T; g,o=np.linalg.lstsq(A,seg[t:t+1200:50],rcond=None)[0]
    st=t-54*50; idx=st+50*np.arange(132)
    if idx[0]<0 or idx[-1]>=len(seg): print(name,'cut'); continue
    lv=(seg[idx]-o)/g; sym=np.clip(2*np.round((lv-1)/2)+1,-3,3).astype(int); evm=np.sqrt(np.mean((lv-sym)**2))*100/3
    bits=[k for s in sym for k in di(s)]; line=f'{s0/fs:.3f}s {z-a} ms {name} corr {c:.3f} dev(+3) {3*g:.0f} Hz offset {o:.0f} Hz error {evm:.1f}%'
    if name=='MS data':
        info=bits[:98]+bits[166:]; stb=bits[98:108]+bits[156:166]; cc=int(''.join(map(str,stb[:4])),2); dt=int(''.join(map(str,stb[4:8])),2)
        ok,v=bptc(info); line+=f' | CC{cc} {T.get(dt,dt)} parity {"ok" if ok else "BAD"} {v.hex()}'
        if dt==6: line+=f' dst {int.from_bytes(v[2:5],"big")} src {int.from_bytes(v[5:8],"big")}'
        if dt in(1,2): line+=f' dst {int.from_bytes(v[3:6],"big")} src {int.from_bytes(v[6:9],"big")}'
    print(line)
