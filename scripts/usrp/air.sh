#!/bin/bash
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# air.sh NAME SECONDS -- radio command: capture on the B210, run the command once it streams
. "$(dirname "$0")/env.sh"
n=$1; secs=$2; shift 3
R=$USRP_HOST
ssh -o BatchMode=yes $R "cd ~/openrtx-usrp && B210_WAIT=25 ./b210-run openrtx timeout 40 python3 sdr_test.py --port B capture --freq ${F:-433.5} --seconds $secs $n.npy > $n.log 2>&1; echo cap \$?; python3 lvl.py $n.npy; python3 sdr_test.py fm-rx $n.npy $n.wav --rate 48000 | tail -1" > build_logs/air/$n.txt 2>&1 &
# UHD is open once the clock is set
for i in $(seq 60); do ssh -o BatchMode=yes $R "grep -q '61.44.*MHz\.' ~/openrtx-usrp/$n.log && grep -q 'Actually got clock rate 61' ~/openrtx-usrp/$n.log" 2>/dev/null && break; sleep 0.3; done
sleep 1; date +%T.%N; "$@"; wait; cat build_logs/air/$n.txt
scp -q -o BatchMode=yes $R:openrtx-usrp/$n.wav build_logs/air/
