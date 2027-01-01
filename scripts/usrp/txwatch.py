#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# txwatch.py SECONDS cmd...: send an rtxctl command and log the TX state seen meanwhile
import sys,struct,time
sys.path.insert(0,'scripts'); import rtxctl
l=rtxctl.Link('/dev/ttyACM0',None); a=rtxctl.build_parser().parse_args(sys.argv[2:])
t0=time.time()
try: a.func(l,a)
except rtxctl.LinkError as e: print('command:',e)
last=None
while time.time()-t0<float(sys.argv[1]):
    p=l.command(0x02); s=(p[0],p[1],struct.unpack_from('<I',p,6)[0],struct.unpack_from('<I',p,12)[0])
    if s!=last: print(f'{time.time()-t0:.2f} mode {s[0]} state {s[1]} tx {s[2]} mW {s[3]}'); last=s
    for e in rtxctl.next_events(l,0): print(f'{time.time()-t0:.2f} event',e.type,e.payload[:24].hex())
