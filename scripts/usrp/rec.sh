#!/bin/bash
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
. "$(dirname "$0")/env.sh"
timeout -s INT 17 python3 scripts/rtxctl.py audio-rx > $S/ax/$1.pcm 2> $S/ax/$1.log &
sleep 1; ssh -o BatchMode=yes $USRP_HOST "cd openrtx-usrp; B210_WAIT=30 timeout 60 ./b210-run openrtx python3 sdr_test.py --port B fm-tx --freq 433.5 --gain 45 --deviation $2 mix.wav 2>&1 | grep -iE 'rror|sent'"; wait; tail -2 $S/ax/$1.log
python3 - <<P
import numpy as np
fs=8000;a=np.fromfile('$S/ax/$1.pcm','<i2').astype(float);print(len(a)/fs,'s peak',abs(a).max() if len(a) else 0)
i=np.arange(int(len(a)*3))/3;np.interp(i,np.arange(len(a)),a).astype('<i2').tofile('$S/ax/$1.raw')
P
[ -s $S/ax/$1.raw ] && $S/ax/d $S/ax/$1.raw
