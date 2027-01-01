#!/bin/bash
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
. "$(dirname "$0")/env.sh"
n=$1
( ssh $USRP_HOST "cd ~/openrtx-usrp; B210_WAIT=20 timeout 35 ./b210-run openrtx python3 iqtx.py fmtone.npy 45 1" > $S/eq_tx.log 2>&1 ) & T=$!
timeout 14 arecord -q -D plughw:CARD=Plus -f S16_LE -r 8000 -c 1 -d 10 $S/eq_$n.wav; wait $T
python3 - $S/eq_$n.wav $n <<'EOP'
import sys,wave,numpy as np
w=wave.open(sys.argv[1]); x=np.frombuffer(w.readframes(w.getnframes()),'<i2')/32768
best=None
for i in range(0,len(x)-4000,2000):
    f=np.abs(np.fft.rfft(x[i:i+4000]*np.hanning(4000)))/1000
    k=int(np.argmax(f[50:]))+50
    if best is None or f[k]>best[1]: best=(k*2,f[k],np.sqrt(np.mean(x[i:i+4000]**2)))
print(sys.argv[2],'peak %d Hz %.1f dB, rms %.1f dB'%(best[0],20*np.log10(best[1]+1e-9),20*np.log10(best[2]+1e-9)))
EOP
