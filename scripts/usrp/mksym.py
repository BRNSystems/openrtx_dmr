#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# symbols of each burst (from dmrdec) -> npz: start time and 132 symbols
import sys,numpy as np
F,O=sys.argv[1:3]; src=open(__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/dmrdec.py').read().replace("    print(line)\n","    B.append((s0/fs,sym)); \n")
B=[]; sys.argv=['x',F]; exec(src,globals()); t0=B[0][0]
np.savez(O,t=np.array([round((t-t0)/.03)*.03 for t,_ in B]),s=np.array([s for _,s in B])); print(len(B),'bursts',(B[-1][0]-t0))
