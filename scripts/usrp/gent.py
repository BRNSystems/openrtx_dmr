#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
import numpy as np,wave
fs=48000; t=np.arange(fs*6)/fs
for n,sub in (('tx_plain',0),('tx_ct',71.9),('tx_ct2',100.0)):
    x=.55*np.sin(2*np.pi*1000*t)+(.2*np.sin(2*np.pi*sub*t) if sub else 0)
    w=wave.open(__import__('os').environ.get('USRP_WORK','build_logs/usrp')+'/'+'%s.wav'%n,'wb'); w.setnchannels(1); w.setsampwidth(2); w.setframerate(fs); w.writeframes((x*32767).astype('<i2').tobytes())
