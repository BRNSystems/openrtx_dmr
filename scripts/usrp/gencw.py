#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
import numpy as np,wave
fs=48000; S=__import__('os').environ.get('USRP_WORK','build_logs/usrp')+'/'
M=dict(zip('ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789',".- -... -.-. -.. . ..-. --. .... .. .--- -.- .-.. -- -. --- .--. --.- .-. ... - ..- ...- .-- -..- -.-- --.. ----- .---- ..--- ...-- ....- ..... -.... --... ---.. ----.".split()))
def mk(name,text,wpm,f=700):
    u=1.2/wpm; k=[]
    for w in text.split():
        for c in w:
            for e in M[c]: k+= [1]*(1 if e=='.' else 3)+[0]
            k+=[0]*2
        k+=[0]*4
    n=int(u*fs); e=np.repeat(np.array([0]*10+k,float),n); r=int(.005*fs); e=np.convolve(e,np.hanning(r)/np.hanning(r).sum(),'same')
    x=.6*e*np.sin(2*np.pi*f*np.arange(len(e))/fs)
    w=wave.open(S+name,'wb'); w.setnchannels(1); w.setsampwidth(2); w.setframerate(fs); w.writeframes((x*32767).astype('<i2').tobytes()); print(name,len(x)/fs)
mk('tx_cw.wav','CQ TEST 390 THE QUICK BROWN FOX JUMPS OVER THE LAZY DOG 0123456789 END OK',25)
