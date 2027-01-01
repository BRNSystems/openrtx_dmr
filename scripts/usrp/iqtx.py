#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
import sys,argparse,numpy as np; sys.path.insert(0,'.'); import sdr_test as T
a=argparse.Namespace(device='type=b200',port='B',freq=433.5e6,gain=float(sys.argv[2])); assert a.gain<=50
T.transmit(a,np.load(sys.argv[1]),int(sys.argv[3])); print('sent on port',a.port)
