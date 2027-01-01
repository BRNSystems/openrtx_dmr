#!/bin/bash
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# play.sh NAME KEEP_S LISTEN_S: send the first KEEP_S of a capture again, decode the answer
. "$(dirname "$0")/env.sh"
ssh -o BatchMode=yes $USRP_HOST "cd openrtx-usrp; B210_WAIT=60 timeout 90 ./b210-run openrtx python3 txrxiq.py $1.npy 433.5 $2 $3 ans.npy 2>&1 | grep -v INFO | tail -1"; scp -q $USRP_HOST:openrtx-usrp/ans.npy $S/; python3 $D/dmrdec.py $S/ans.npy | cut -c1-170 | tail -${4:-4}
