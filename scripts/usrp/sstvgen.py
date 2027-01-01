#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# sstvgen.py MODE WAV [MAXSEC]: independent SSTV sender by the published timings (ms), 24 kHz WAV
import sys,wave,numpy as np
from PIL import Image,ImageDraw
def pd(vis,scan,w,rows): return (vis,w,rows,'pd',scan)
M={'pd50':pd(93,91.52,320,256),'pd90':pd(99,170.24,320,256),'pd120':pd(95,121.6,640,496),'pd160':pd(98,195.584,512,400),'pd180':pd(96,183.04,640,496),'pd240':pd(97,244.48,640,496),'pd290':pd(94,228.8,800,616),
 'm1':(44,320,256,'mar',146.432),'m2':(40,320,256,'mar',73.216),'s1':(60,320,256,'sco',138.24),'s2':(56,320,256,'sco',88.064),
 'r36':(8,320,240,'r36',88),'r72':(12,320,240,'r72',138),'sc2':(55,320,256,'sc2',235)}
vis,W,H,kind,sc=M[sys.argv[1]]; fs=24000; F=[]; T=[0.0]
def tone(f,ms): F.append((T[0],np.array([f]),ms)); T[0]+=ms
def scan(v,ms): F.append((T[0],1500+np.asarray(v,float)/255*800,ms)); T[0]+=ms
im=Image.new('RGB',(W,H)); d=ImageDraw.Draw(im); c=[(255,255,255),(255,255,0),(0,255,255),(0,255,0),(255,0,255),(255,0,0),(0,0,255),(0,0,0)]
for i in range(8): d.rectangle([i*W//8,0,(i+1)*W//8-1,H//2],fill=c[i])
for x in range(W): d.line([x,H//2,x,H*5//8],fill=(x*255//W,)*3)
d.rectangle([0,H*5//8,W,H],fill=(20,20,80)); d.line([0,H*5//8,W,H],fill=(255,200,0),width=max(1,W//160))
t=Image.new('L',(60,11)); ImageDraw.Draw(t).text((1,0),sys.argv[1].upper()+' SDR',fill=255); t=t.resize((W*3//4,H*3//16)); im.paste((255,255,255),(W//10,H*3//4),t)
A=np.asarray(im).astype(float); R,G,B=A[...,0],A[...,1],A[...,2]
Y=16+.003906*(65.738*R+129.057*G+25.064*B); RY=128+.003906*(112.439*R-94.154*G-18.285*B); BY=128+.003906*(-37.945*R-74.494*G+112.439*B)
tone(1900,300); tone(1200,10); tone(1900,300); tone(1200,30)
b=[vis>>i&1 for i in range(7)]; b.append(sum(b)%2)
for x in b: tone(1100 if x else 1300,30)
tone(1200,30)
if kind=='sco': tone(1200,9)
for l in range(H):
    if kind=='pd':
        if l%2: continue
        tone(1200,20); tone(1500,2.08); scan(Y[l],sc); scan((RY[l]+RY[l+1])/2,sc); scan((BY[l]+BY[l+1])/2,sc); scan(Y[l+1],sc)
    elif kind=='mar':
        tone(1200,4.862); tone(1500,.572)
        for C in (G,B,R): scan(C[l],sc); tone(1500,.572)
    elif kind=='sco':
        tone(1500,1.5); scan(G[l],sc); tone(1500,1.5); scan(B[l],sc); tone(1200,9); tone(1500,1.5); scan(R[l],sc)
    elif kind=='sc2':
        tone(1200,5.5225); tone(1500,.5)
        for C in (R,G,B): scan(C[l],sc)
    elif kind=='r72':
        tone(1200,9); tone(1500,3); scan(Y[l],138); tone(1500,4.5); tone(1900,1.5); scan(RY[l],69); tone(2300,4.5); tone(1500,1.5); scan(BY[l],69)
    else:
        m=l//2*2; tone(1200,9); tone(1500,3); scan(Y[l],88)
        if l%2==0: tone(1500,4.5); tone(1900,1.5); scan((RY[m]+RY[m+1])/2,44)
        else: tone(2300,4.5); tone(1900,1.5); scan((BY[m]+BY[m+1])/2,44)
f=np.empty(int(T[0]*fs/1000)); 
for s,v,ms in F:
    a=int(np.ceil(s*fs/1000)); e=min(len(f),int(np.ceil((s+ms)*fs/1000))); k=(((np.arange(a,e)*1000/fs-s)/ms)*len(v)).astype(int).clip(0,len(v)-1); f[a:e]=v[k]
if len(sys.argv)>3: f=f[:int(float(sys.argv[3])*fs)]
f=np.r_[np.full(fs//2,1900.),f]; x=.6*np.sin(2*np.pi*np.cumsum(f)/fs)
x=np.repeat(x,2); x=np.convolve(x,[.25,.5,.25],'same')
w=wave.open(sys.argv[2],'wb'); w.setparams((1,2,48000,0,'NONE','')); w.writeframes((x*32767).astype('<i2').tobytes()); print(sys.argv[1],'%.1f s of %.1f'%(len(x)/48000,T[0]/1000))
