#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# mkrep.py IN OUT N GAP_MS: the first burst of IN, N times, GAP_MS apart (+7 ms each, to walk through the slot phase)
import sys,numpy as np
x=np.load(sys.argv[1]).astype(np.complex64); b=240; p=(np.abs(x[:len(x)//b*b])**2).reshape(-1,b).mean(1)
on=np.flatnonzero(p>p.max()*.05); s=e=on[0]
while p[e+1]>p.max()*.05: e+=1
y=x[(s-3)*b:(e+4)*b]; n=int(sys.argv[3]); g=int(sys.argv[4])
z=np.zeros(b*(n*(g+7)+1500),np.complex64)
for i in range(n):
    o=(1000+i*(g+7))*b; z[o:o+len(y)]=y
np.save(sys.argv[2],z)
