#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
import sys,wave,numpy as np,importlib.util
sp=importlib.util.spec_from_file_location('t','scripts/sdr_test.py');t=importlib.util.module_from_spec(sp);sp.loader.exec_module(t)
for n in sys.argv[1:]:
    x=np.load('../'+n+'.npy');p=np.abs(x)**2;p=np.convolve(p,np.ones(480)/480,'same')[::5]
    f=t.lowpass(t.discriminator(x),15)[::5];on=p[:len(f)]>p.max()/30
    m=(np.percentile(f[on],3)+np.percentile(f[on],97))/2
    f=np.clip((f-m)*4,-32767,32767).astype('<i2');o=n.split('/')[-1]+'.wav'
    w=wave.open(o,'wb');w.setnchannels(1);w.setsampwidth(2);w.setframerate(48000);w.writeframes(f.tobytes());print(n,len(f)/48000,'on',on.mean(),'mid',int(m))
