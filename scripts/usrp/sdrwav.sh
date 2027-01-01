#!/bin/bash
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# sdrwav.sh WAV [DEVIATION]: the B210 sends a WAV by FM, port B, ${F:-433.5} MHz, gain 45
. "$(dirname "$0")/env.sh"
ssh -o BatchMode=yes $USRP_HOST "cd ~/openrtx-usrp; B210_WAIT=30 timeout ${SECONDS_MAX:-60} ./b210-run openrtx python3 sdr_test.py --port B fm-tx --freq ${F:-433.5} --gain 45 --deviation ${2:-3000} $1 2>&1 | grep -vE 'INFO' | tail -2"
