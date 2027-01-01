#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""rec.py OUT SECONDS: the radio's audio as WAV, and its RSSI over time as CSV."""
import struct, subprocess, sys, time
sys.path.insert(0, 'scripts'); import rtxctl
out, secs = sys.argv[1], int(sys.argv[2])
link = rtxctl.Link('/dev/ttyACM0', None)
start = time.time()
rec = subprocess.Popen(['arecord', '-q', '-D', 'plughw:CARD=Plus', '-f', 'S16_LE', '-r', '8000', '-c', '1', '-d', str(secs), out + '.wav'])
with open(out + '.csv', 'w') as f:
    while rec.poll() is None:
        try:
            p = link.command(0x02)
            f.write(f"{time.time()-start:.3f},{struct.unpack_from('<h', p, 10)[0]},{p[1]}\n"); f.flush()
        except rtxctl.LinkError as e:
            f.write(f"{time.time()-start:.3f},,{e}\n")
        time.sleep(0.03)
print('arecord exit', rec.returncode)
