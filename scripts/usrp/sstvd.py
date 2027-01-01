#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# sstvd.py WAV PNG: independent SSTV decoder (VIS, then lines by the published timings, ms)
import sys,wave,numpy as np
from PIL import Image
w=wave.open(sys.argv[1]); fs=w.getframerate(); x=np.frombuffer(w.readframes(w.getnframes()),'<i2').astype(float); x-=x.mean()
N=len(x); X=np.fft.fft(x); X[N//2:]=0; f=np.fft.fftfreq(N,1/fs); X[(f<900)|(f>2700)]=0; a=np.fft.ifft(X)
fr=np.angle(a[1:]*np.conj(a[:-1]))*fs/2/np.pi; k=int(fs*.0006)|1; fr=np.convolve(fr,np.ones(k)/k,'same')
def run(f0,d,tol): return np.convolve((np.abs(fr-f0)<tol).astype(float),np.ones(int(d*fs))/int(d*fs),'valid')
c=np.where(run(1900,.25,50)>.9)[0]
if not len(c): sys.exit('no leader')
st=[i for i in np.where(run(1200,.025,60)>.9)[0] if i>c[0]+.4*fs][0]/fs
bits=[int(np.median(fr[int((st+.03*(i+1)+.008)*fs):int((st+.03*(i+1)+.022)*fs)])<1200) for i in range(8)]; vis=sum(b<<i for i,b in enumerate(bits[:7]))
# mode: name, period, lines (per sync), sync length, offset of sync in the period, {channel: (start after sync start, length)}
M={93:('PD50',388.16,128,20,0,dict(Y=(22.08,91.52),V=(113.6,91.52),U=(205.12,91.52),Z=(296.64,91.52))),
   99:('PD90',703.04,128,20,0,dict(Y=(22.08,170.24),V=(192.32,170.24),U=(362.56,170.24),Z=(532.8,170.24))),
   95:('PD120',508.48,248,20,0,dict(Y=(22.08,121.6),V=(143.68,121.6),U=(265.28,121.6),Z=(386.88,121.6))),
   56:('Scottie S2',277.692,256,9,0,dict(R=(10.5,88.064),G=(10.5+88.064+1.5,88.064),B=(10.5+2*88.064+3,88.064))),
   60:('Scottie S1',428.22,256,9,0,dict(R=(10.5,138.24),G=(10.5+138.24+1.5,138.24),B=(10.5+2*138.24+3,138.24))),
   40:('Martin M2',226.798,256,4.862,0,dict(G=(5.434,73.216),B=(5.434+73.788,73.216),R=(5.434+2*73.788,73.216))),
   44:('Martin M1',446.446,256,4.862,0,dict(G=(5.434,146.432),B=(5.434+147.004,146.432),R=(5.434+2*147.004,146.432))),
   12:('Robot 72',300.0,240,9,0,dict(Y=(12,138),V=(12+138+6,69),U=(12+138+6+69+6,69))),
   55:('SC2-180',711.0437,256,5.5225,0,dict(R=(6.0225,235),G=(241.0225,235),B=(476.0225,235)))}
print('VIS',vis,'parity','ok' if sum(bits)%2==0 else 'BAD',M.get(vis,('?',))[0])
n,per,L,sl,_,ch=M[vis]; t0=st+.27+.03
d=int(sl*1e-3*fs); s=np.convolve((np.abs(fr-1200)<120).astype(float),np.ones(d)/d,'valid')
P=per*1e-3; pos=[]; first=None
i0=int((t0-.012)*fs); i1=int((t0+P*1.05)*fs); seg=s[i0:i1]; j=np.where(seg>.75)[0]
if not len(j): sys.exit('no line sync')
# Scottie sends one sync before line 1: take the one inside the line
j=j[0]; g=j+np.argmax(s[i0+j:i0+j+d]); cur=(i0+g)/fs
if n[0:3]=='Sco' and cur-t0<.02: cur+=P*0+ (3+2*ch['R'][1]+9)*1e-3
for l in range(L+2):
    a0=int((cur-.004)*fs); q=s[a0:a0+int(.008*fs)]
    if len(q)==0: break
    if q.max()>.6:
        m=np.where(q>=q.max()-1e-9)[0].mean(); cur=(a0+m)/fs; pos.append((l,cur))
    cur+=P
pos=np.array(pos); fit=np.polyfit(pos[:,0],pos[:,1],1); res=pos[:,1]-np.polyval(fit,pos[:,0])
print('%d of %d syncs, period %.4f ms (published %.4f, %+.0f ppm), jitter %.3f ms'%(len(pos),L,fit[0]*1e3,per,(fit[0]*1e3/per-1)*1e6,res.std()*1e3))
W=320; t=np.arange(len(fr)); cs=np.r_[0,np.cumsum(fr)]
def col(t1,ln): 
    e=((t1+np.arange(W+1)*ln/W)*fs).clip(0,len(fr)-1); v=np.interp(e,np.arange(len(cs)),cs); return ((np.diff(v)/np.diff(e))-1500)/800*255
C={c:np.array([col(np.polyval(fit,l)+o*1e-3,ln*1e-3) for l in range(L)]) for c,(o,ln) in ch.items()}
if n[:3]=='Sco': # G and B of a line come before its sync
    for c in 'GB': C[c]=np.array([col(np.polyval(fit,l-1)+ch[c][0]*1e-3,ch[c][1]*1e-3) for l in range(L)])
rgb=lambda y,v,u: np.stack([y+1.402*(v-128),y-.714*(v-128)-.344*(u-128),y+1.772*(u-128)],-1)
if 'Z' in C:
    im=np.zeros((2*L,W,3)); im[0::2]=rgb(C['Y'],C['V'],C['U']); im[1::2]=rgb(C['Z'],C['V'],C['U'])
elif 'Y' in C: im=rgb(C['Y'],C['V'],C['U'])
else: im=np.stack([C['R'],C['G'],C['B']],-1)
Image.fromarray(im.clip(0,255).astype('uint8')).save(sys.argv[2])
