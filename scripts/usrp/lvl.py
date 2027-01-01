#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
import sys,numpy as np
x=np.load(sys.argv[1]); fs=240000; x=x[len(x)//20:]
print('n',len(x),'rms dBFS',round(20*np.log10(np.sqrt(np.mean(np.abs(x)**2))),1),'peak',round(float(np.abs(x).max()),3))
b=len(x)//2400; p=10*np.log10(np.mean(np.abs(x[:b*2400].reshape(b,-1))**2,1)+1e-15); print('10 ms power min/med/max',p.min().round(1),np.median(p).round(1),p.max().round(1))
