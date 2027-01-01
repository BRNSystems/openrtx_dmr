#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
import numpy as np, re
src=open(__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/m17lv.py').read()
ns={}; exec('import numpy as np\nsps=50\n'+src[src.index('def rrc'):src.index("p=np.conv")],ns); h=ns['rrc'](); h=h/ (h**2).sum()  # RC peak = 1
rng=np.random.default_rng(1); fs=240000
pre=np.tile([1,-1],384); dat=rng.choice([-1,-1/3,1/3,1],768); s=np.r_[pre,dat]
imp=np.zeros(len(s)*50); imp[::50]=s; f=np.convolve(imp,h,'same')*2400
iq=np.exp(2j*np.pi*np.cumsum(f)/fs); n=lambda k:.01*(rng.normal(size=k)+1j*rng.normal(size=k))
x=np.r_[n(fs),iq+n(len(iq)),n(fs)].astype(np.complex64); np.save(__import__('os').environ.get('USRP_WORK','build_logs/usrp')+'/'+'ideal.npy',x)
