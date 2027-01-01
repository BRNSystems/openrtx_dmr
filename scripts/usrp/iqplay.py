#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# iqplay.py NPY FREQ_MHZ GAIN: send the burst found in a capture again, port B
import sys,argparse,numpy as np; sys.path.insert(0,'.'); import sdr_test as T
x=np.load(sys.argv[1]).astype(np.complex64); f=float(sys.argv[2]); T.check_freq(f*1e6)
b=240; p=(np.abs(x[:len(x)//b*b])**2).reshape(-1,b).mean(1); on=np.flatnonzero(p>p.max()*.05)
i,j=max(0,on[0]-20)*b,(on[-1]+20)*b; y=x[i:j]; y=y/np.percentile(np.abs(y),99)*.6
a=argparse.Namespace(device='type=b200',port='B',freq=f*1e6,gain=float(sys.argv[3])); assert a.gain<=50
T.transmit(a,y.astype(np.complex64),1); print('played %s %.2f s on port %s'%(sys.argv[1],len(y)/T.RATE,a.port))
