#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
import numpy as np
x=np.load('utxt.npy').astype(np.complex64); b=240; p=(np.abs(x[:len(x)//b*b])**2).reshape(-1,b).mean(1); on=np.flatnonzero(p>p.max()*.05); y=x[(on[0]-5)*b:(on[-1]+6)*b]; A=np.percentile(np.abs(y),99)
c=(A*np.exp(2j*np.pi*700*np.arange(24000*2)/240000)).astype(np.complex64)
np.save('L_carrier.npy',np.r_[np.zeros(9600),c,y].astype(np.complex64))
h=y[:60*b]; np.save('L_head3.npy',np.r_[np.zeros(9600),h,h,h,y].astype(np.complex64))
np.save('L_twice.npy',np.r_[np.zeros(9600),y,np.zeros(7200),y].astype(np.complex64)); np.save('L_plain.npy',np.r_[np.zeros(9600),y].astype(np.complex64))
