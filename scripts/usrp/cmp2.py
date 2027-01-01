#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
import sys
ref=open(sys.argv[1]).read().split(); got=[l.split(': ')[1].strip() for l in open(sys.argv[2]) if 'data burst type' in l]; n=len(ref); names=sys.argv[3:]
p=[i for i,g in enumerate(got) if g[:20]==ref[0][:20]]
for k,i in enumerate(p):
    g=got[i:(p+[len(got)])[k+1]]; print(names[k] if k<len(names) else k,len(g),[(j,bin(int(a,16)^int(b,16)).count('1')) for j,(a,b) in enumerate(zip(ref,g)) if a!=b])
