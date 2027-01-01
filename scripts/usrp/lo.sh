#!/bin/bash
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
. "$(dirname "$0")/env.sh"
ssh -o BatchMode=yes $USRP_HOST "cd openrtx-usrp; B210_WAIT=30 timeout 60 ./b210-run openrtx python3 sdr_test.py --port B fm-tx --freq 433.5 --gain 45 --deviation $1 mix.wav 2>&1 | grep -iE 'rror|sent'"; python3 scripts/rtxctl.py crash | grep " A lo" | tail -9
