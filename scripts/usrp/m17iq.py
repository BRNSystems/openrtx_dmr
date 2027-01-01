#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# 24 kHz baseband -> FM IQ at the transmit rate of sdr_test.py
import sys, numpy as np; sys.path.insert(0,'scripts')
from scipy.signal import resample_poly
import inspect, sdr_test as T
src,dst,off=sys.argv[1],sys.argv[2],float(sys.argv[3])
rate=int(sys.argv[4]); b=np.fromfile(src,'<i2').astype(float); print('peak',abs(b).max())
b=resample_poly(b,rate//24000,1); b*=2400/np.percentile(abs(b),99.5)*1.0
np.save(dst,(0.7*np.exp(2j*np.pi*np.cumsum(b+off)/rate)).astype(np.complex64)); print(len(b)/rate,'s')
