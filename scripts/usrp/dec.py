#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# dec.py WAV: AFSK1200 frames of a wav file, with their preamble, twist and check
import sys,wave,numpy as np
w=wave.open(sys.argv[1]);fs=w.getframerate();a=np.frombuffer(w.readframes(w.getnframes()),'<i2').astype(float)
n=int(fs/1200);t=np.arange(len(a))/fs;k=np.ones(n)/n
def env(f): return np.abs(np.convolve(a*np.exp(-2j*np.pi*f*t),k,'same'))
m,s=env(1200),env(2200)
def crc(b):
    c=0xffff
    for x in b:
        c^=x
        for _ in range(8): c=(c>>1)^0x8408 if c&1 else c>>1
    return c^0xffff
seen={}
for g in (.5,.7,1,1.4,2,3):
  d=m>s*g; sp=fs/1200.
  ph=0.;bits=[];pos=[];last=d[0];prev=d[0]
  for i in range(1,len(d)):
    if d[i]!=last: ph+= (0 if ph<.5 else 1-ph)*.4 if ph>=.5 else -ph*.4; last=d[i]
    o=ph;ph+=1/sp
    if o<.5<=ph: bits.append(int(d[i]==prev));prev=d[i];pos.append(i)
    if ph>=1: ph-=1
  st=''.join(map(str,bits));F='01111110';i=st.find(F)
  while i>=0:
    j=st.find(F,i+8)
    if j<0: break
    seg=st[i+8:j]; 
    if len(seg)>120:
      u=seg.replace('111110','11111');by=bytes(int(u[q:q+8][::-1],2) for q in range(0,len(u)-7,8))
      if len(by)>17 and crc(by[:-2])==by[-2]|by[-1]<<8:
        at=pos[i]; key=round(at/fs,1)
        if key not in seen:
          p=0
          while i-8*(p+1)>=0 and st[i-8*(p+1):i-8*p]==F:p+=1
          z=slice(pos[i+8],pos[j]); seen[key]=1
          print('%.2f s flags %d twist %.1f dB level %d'%(at/fs,p+1,20*np.log10(np.percentile(s[z],90)/np.percentile(m[z],90)),abs(a[z]).max()),''.join(chr(c>>1) for c in by[:14]),by[14:-2])
    i=j
