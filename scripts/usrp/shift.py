#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# shift.py IN OUT HZ: move a capture in frequency
import sys,numpy as np
x=np.load(sys.argv[1]).astype(np.complex64); np.save(sys.argv[2],(x*np.exp(2j*np.pi*float(sys.argv[3])*np.arange(len(x))/240000)).astype(np.complex64))
