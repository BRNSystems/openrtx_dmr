#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Stage meson.build: HEAD's, plus the working copy's lines naming the files
import subprocess, sys
files = sys.argv[1:]
head = subprocess.run(['git', 'show', 'HEAD:meson.build'], capture_output=True,
                      text=True, check=True).stdout.split('\n')
work = open('meson.build').read().split('\n')
out = list(head)
for i, l in enumerate(work):
    if not any(f in l for f in files):
        continue
    nth = work[:i + 1].count(l)
    if out.count(l) >= nth:
        continue
    # after the previous working line already in out, same occurrence
    j = i - 1
    while True:
        prev = work[j]
        k = work[:j + 1].count(prev)
        idx = [n for n, x in enumerate(out) if x == prev]
        if len(idx) >= k:
            out.insert(idx[k - 1] + 1, l)
            break
        j -= 1
text = '\n'.join(out)
sha = subprocess.run(['git', 'hash-object', '-w', '--stdin'], input=text,
                     capture_output=True, text=True, check=True).stdout.strip()
subprocess.run(['git', 'update-index', '--cacheinfo',
                f'100644,{sha},meson.build'], check=True)
