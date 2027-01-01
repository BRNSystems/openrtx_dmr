#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# watch.py SECONDS: changes of the radio's state (RX/TX) and the strongest signal of each part
import sys,time; sys.path.insert(0,'scripts'); import rtxctl as R
l=R.Link(R.default_port(),None); t0=time.time(); last=None; m=-200; since=t0
while time.time()-t0<float(sys.argv[1]):
    s=l.status(); k=(s['op'],s['rssi']>-75 if s['op']!=2 else None)
    if k!=last:
        if last: print('%5.1f-%5.1f s %s max %d dBm'%(since-t0,time.time()-t0,{(1,True):'RX signal',(1,False):'RX quiet'}.get(last,'TX'),m),flush=True)
        last=k; since=time.time(); m=-200
    m=max(m,s['rssi']); time.sleep(.08)
print('%5.1f-end %s max %d'%(since-t0,last,m))
