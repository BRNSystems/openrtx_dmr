#!/bin/bash
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# rptx.sh NPY N FREQ : N plays in one UHD session, 1.2 s apart; prints MSG events
. "$(dirname "$0")/env.sh"
a=$(date -u +%T); ssh -o BatchMode=yes $USRP_HOST "cd openrtx-usrp; python3 -c \"
import numpy as np
x=np.load('$1.npy').astype(np.complex64); np.save('RP.npy',np.concatenate([np.r_[x,np.zeros(240000,np.complex64)] for _ in range($2)]))\"; B210_WAIT=30 timeout 60 ./b210-run openrtx python3 iqplay.py RP.npy $3 ${4:-41} 2>&1 | grep rror"; sleep 1.3; echo "$1 $3: $(python3 scripts/rtxctl.py events | awk -v a=$a '$2>=a' | grep -c 'MSG DMR') of $2"
