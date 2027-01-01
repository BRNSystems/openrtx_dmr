#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# dmrtx.py SYMS.npz OFFSET_HZ GAIN [REPEAT]: clean DMR bursts, 4FSK +-1944/648 Hz, RRC 0.2, RF port B
import sys,argparse,numpy as np
sys.path.insert(0,'.'); import sdr_test as T
z=np.load(sys.argv[1]); fs=T.RATE; sp=50
a=argparse.Namespace(device='type=b200',port='B',freq=433.5e6,gain=float(sys.argv[3])); assert 0<=a.gain<=50
n=np.arange(-200,201)/sp; al=.2
with np.errstate(all='ignore'): h=(np.sin(np.pi*n*(1-al))+4*al*n*np.cos(np.pi*n*(1+al)))/(np.pi*n*(1-(4*al*n)**2))
h[200]=1-al+4*al/np.pi; b=np.abs(np.abs(n)-1/(4*al))<1e-9; h[b]=al/np.sqrt(2)*((1+2/np.pi)*np.sin(np.pi/4/al)+(1-2/np.pi)*np.cos(np.pi/4/al))
h/=h.sum()/sp
N=int((z['t'][-1]+.1)*fs); f=np.zeros(N); g=np.zeros(N)
for t,s in zip(z['t'],z['s']):
    i=int((t+.02)*fs); f[i:i+132*sp:sp]=s; g[i-120:i+131*sp+121]=1
f=np.convolve(f,h,'same')*648+float(sys.argv[2])
g=np.convolve(g,np.hanning(120)/np.hanning(120).sum(),'same')
iq=(.5*g*np.exp(2j*np.pi*np.cumsum(f)/fs)).astype(np.complex64)
if len(sys.argv)>5: np.save(sys.argv[5],iq); sys.exit()
T.transmit(a,iq,int(sys.argv[4]) if len(sys.argv)>4 else 1); print('sent',len(iq)/fs,'s at gain',a.gain)
