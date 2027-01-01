#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
import numpy as np,subprocess,re,sys
from scipy.signal import firwin,lfilter
from concurrent.futures import ThreadPoolExecutor
S=__import__('os').environ.get('USRP_WORK','build_logs/usrp')+'/'; fs=240000; f2=48000
x=np.load(S+sys.argv[1]+'.npy'); y=np.convolve(x,firwin(257,9000,fs=fs),'same'); d=np.angle(y[1:]*np.conj(y[:-1]))*fs/2/np.pi
p=np.abs(y[1:])**2; on=np.flatnonzero(p>np.percentile(p,99)*.05); d=d[on[0]:on[-1]]; d=np.convolve(d,firwin(65,6000,fs=fs),'same')[::5]
def run(a):
    g,fc=a; z=d-np.median(d)
    if fc:
        k=1-np.exp(-2*np.pi*fc/f2); lp=lfilter([k],[1,-(1-k)],z,zi=[(1-k)*0])[0]; z=z-(1-1/g)*lp
    n=S+'lf_%g_%g.raw'%(g,fc); np.clip(z*4,-32000,32000).astype('<i2').tofile(n)
    o=subprocess.run(['build_linux/m17_replay_tool','-r','48000',n],capture_output=True,text=True).stdout
    import os; os.remove(n)
    v=dict(re.findall(r'(\w+) +(\d+)',o)); return g,fc,v.get('lsfValid'),v.get('streamFrames'),v.get('streamMissed'),v.get('streamRejected'),v.get('streamEnds')
print('gain fc lsf frames missed rejected ends')
with ThreadPoolExecutor(4) as e:
    for r in e.map(run,[(1,0)]+[(g,fc) for g in (1.4,1.7,2,2.5) for fc in (30,60,100,150,220)]): print(*r)
