#!/bin/bash
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# the B210 sends EV1527 code A5C3F8 for a second on 433.5 MHz; the radio lists what it hears
. "$(dirname "$0")/env.sh"
r() { python3 scripts/rtxctl.py "$@"; }
r freq 433.5; r bandwidth 25; r mode ook; r ook status
ssh $USRP_HOST "cd ~/openrtx-usrp; B210_WAIT=60 ./b210-run openrtx timeout 40 python3 iqtx.py ev1527.npy ${1:-30} 1" 2>&1 | tail -1; sleep 1; r ook status; r ook list
