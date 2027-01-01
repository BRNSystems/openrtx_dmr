#!/bin/bash
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
. "$(dirname "$0")/env.sh"
( ssh $USRP_HOST "cd ~/openrtx-usrp; B210_WAIT=20 timeout 35 ./b210-run openrtx python3 iqtx.py fmtone.npy 45 1" > $S/eq_tx.log 2>&1 ) & T=$!
for i in 1 2 3 4 5 6 7 8; do echo "$1 $(python3 scripts/rtxctl.py memory | tr '\n' ' ' | cut -c1-110) $(python3 scripts/rtxctl.py status | grep -iE 'rssi|squelch' | tr '\n' ' ')"; sleep .9; done | sort | uniq -c; wait $T
