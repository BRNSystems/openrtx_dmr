#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
import sys,wave,numpy as np
w=wave.open(sys.argv[1]); fs=w.getframerate(); x=np.frombuffer(w.readframes(w.getnframes()),'<i2').astype(float); x-=x.mean()
N=len(x); X=np.fft.fft(x); X[N//2:]=0; f=np.fft.fftfreq(N,1/fs); X[(f<900)|(f>2700)]=0; a=np.fft.ifft(X)
fr=np.angle(a[1:]*np.conj(a[:-1]))*fs/2/np.pi; k=int(fs*.0008); fr=np.convolve(fr,np.ones(k)/k,'same')
env=np.convolve(np.abs(a),np.ones(480)/480,'same')
def m(t,d): i=int(t*fs); return np.median(fr[i:i+max(1,int(d*fs))])
s=np.convolve((np.abs(fr-1900)<40).astype(float),np.ones(int(.3*fs))/int(.3*fs),'valid'); c=np.where(s>.9)[0]
if not len(c): sys.exit('no leader')
for t0 in (c[0]/fs,):
    # start bit: first long 1200 Hz after the second leader
    g=np.convolve((np.abs(fr-1200)<60).astype(float),np.ones(int(.025*fs))/int(.025*fs),'valid'); st=[i for i in np.where(g>.9)[0] if i/fs>t0+.5][0]/fs
    bits=[int(m(st+.03*(i+1)+.008,.014)<1200) for i in range(8)]; print('leader at %.2f, VIS %d parity %s'%(t0,sum(b<<i for i,b in enumerate(bits[:7])),'ok' if sum(bits)%2==0 else 'bad'))
sy=np.convolve((np.abs(fr-1200)<80).astype(float),np.ones(int(.008*fs))/int(.008*fs),'valid'); p=[];i=int((st+.29)*fs)
while i<len(sy):
    j=i+np.argmax(sy[i:i+int(.03*fs)]) if len(sy[i:i+int(.03*fs)]) else 0
    if not j or sy[j]<.7: break
    p.append(j/fs); i=j+int(.135*fs)
p=np.array(p); fit=np.polyfit(np.arange(len(p)),p,1); print(len(p),'line syncs, period %.4f ms, jitter %.3f ms'%(fit[0]*1e3,np.std(p-np.polyval(fit,np.arange(len(p))))*1e3))
col=lambda t,d,n: np.clip((np.interp((t+np.arange(n)*d/n+d/n/2)*fs,np.arange(len(fr)),fr)-1500)/800*255,0,255)
L=min(240,len(p)); Y=np.zeros((L,320)); C=np.zeros((L,160))
for l in range(L): t=np.polyval(fit,l)+.0085; Y[l]=col(t+.0035,.088,320); C[l]=col(t+.0035+.088+.006,.044,160)
from PIL import Image
im=np.zeros((L,320,3))
for l in range(L//2*2):
    e=l//2*2; ry=np.repeat(C[e],2)-128; by=np.repeat(C[e+1],2)-128; y=Y[l]
    im[l]=np.stack([y+1.402*ry,y-.714*ry-.344*by,y+1.772*by],1)
Image.fromarray(np.clip(im,0,255).astype('uint8')).save(sys.argv[2])
