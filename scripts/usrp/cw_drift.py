#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
import sys
import numpy as np
sys.path.insert(0, 'scripts')
import sdr_test as t
# Carrier frequency through each key-down: offset of the capture's tuning
for path in sys.argv[1:]:
    iq = np.load(path)
    step = t.RATE // 1000  # 1 ms
    p = np.array([np.mean(np.abs(iq[i:i+step])**2) for i in range(0, len(iq)-step, step)])
    on = p > 0.1 * p.max()
    edges = np.flatnonzero(np.diff(on.astype(int)))
    marks = []
    starts = [e+1 for e in edges if not on[e]]
    for s in starts:
        e = s
        while e < len(on) and on[e]:
            e += 1
        if e - s >= 30:
            marks.append((s, e))
    print(path.split('/')[-1], len(marks), "marks")
    rows = []
    for s, e in marks:
        seg = iq[s*step:e*step]
        f = t.lowpass(t.discriminator(seg), t.RATE // 2000)  # 0.5 ms smoothing
        ms = lambda a, b: np.median(f[int(a*t.RATE/1000):int(b*t.RATE/1000)])
        L = (e - s)
        rows.append((L, ms(0, 2), ms(2, 10), ms(10, 30), ms(L-20, L-2)))
    for L, a, b, c, d in rows:
        print(f"  {L:4d} ms: 0-2 ms {a:+7.0f}  2-10 {b:+7.0f}  10-30 {c:+7.0f}  end {d:+7.0f} Hz")
