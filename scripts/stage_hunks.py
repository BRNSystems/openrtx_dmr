#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# stage_hunks.py FILE N1,N2,...: stage only those hunks (1-based) of FILE's diff
import subprocess, sys
f, keep = sys.argv[1], {int(x) for x in sys.argv[2].split(',')}
d = subprocess.run(['git', 'diff', '-U1', f], capture_output=True, text=True,
                   check=True).stdout.rstrip('\n').split('\n')
head, hunks, cur = [], [], None
for l in d:
    if l.startswith('@@'):
        cur = [l]; hunks.append(cur)
    elif cur is None:
        head.append(l)
    else:
        cur.append(l)
out = head + [l for i, h in enumerate(hunks, 1) if i in keep for l in h]
subprocess.run(['git', 'apply', '--cached', '--recount', '-'],
               input='\n'.join(out) + '\n', text=True, check=True)
