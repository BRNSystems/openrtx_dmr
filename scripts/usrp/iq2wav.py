#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
import sys,wave,numpy as np
sys.argv=[sys.argv[0]]+sys.argv[1:]
import importlib.util
sp=importlib.util.spec_from_file_location('t','scripts/sdr_test.py');t=importlib.util.module_from_spec(sp);sp.loader.exec_module(t)
x=np.load(sys.argv[1]);f=t.discriminator(x);f=t.lowpass(f,24)[::5]
# carrier present mask for the mean
f=f-np.median(f) if len(sys.argv)<4 else f-float(sys.argv[3])
w=wave.open(sys.argv[2],'wb');w.setnchannels(1);w.setsampwidth(2);w.setframerate(48000);w.writeframes(np.clip(f*8,-32767,32767).astype('<i2').tobytes());print(len(f)/48000)
