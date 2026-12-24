#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# edit_replace.py FILE: stdin holds blocks "@@@@\nold\n====\nnew\n%%%%\n"; each old
# must occur once; all or nothing.
import sys
p = sys.argv[1]
s = open(p).read()
data = sys.stdin.read()
for blk in data.split('@@@@\n')[1:]:
    body = blk.split('%%%%\n')[0]
    old, new = body.split('====\n')
    n = s.count(old)
    if n != 1:
        sys.exit(f'{p}: {n} matches for:\n{old}')
    s = s.replace(old, new)
open(p, 'w').write(s)
