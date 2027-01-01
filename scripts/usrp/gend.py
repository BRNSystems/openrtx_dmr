#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# DCS test signals: 1 kHz tone with a DCS word below it
import numpy as np,wave
fs=48000; S=__import__('os').environ.get('USRP_WORK','build_logs/usrp')+'/'
def word(c):
    d=c|0x800; r=d<<11
    for i in range(22,10,-1):
        if (r>>i)&1: r^=0xC75<<(i-11)
    return ((r&0x7ff)<<12)|d
assert word(0o23)==0x763813
t=np.arange(fs*6)/fs
for n,c,pol in (('tx_d023n',0o23,1),('tx_d023i',0o23,-1),('tx_d754n',0o754,1)):
    k=(t*134.4).astype(int)%23; b=np.array([(word(c)>>i)&1 for i in range(23)])*2-1
    d=b[k].astype(float); F=np.fft.rfft(d); q=np.fft.rfftfreq(len(d),1/fs); F[q>250]=0; d=np.fft.irfft(F,len(d))
    x=.55*np.sin(2*np.pi*1000*t)+.15*pol*d
    w=wave.open(S+n+'.wav','wb'); w.setnchannels(1); w.setsampwidth(2); w.setframerate(fs); w.writeframes((x*32767).astype('<i2').tobytes()); print(n,abs(x).max())
