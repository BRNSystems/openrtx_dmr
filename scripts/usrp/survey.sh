#!/bin/bash
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# survey.sh NAME MODE CMD... : capture 7 s while the radio sends in MODE
. "$(dirname "$0")/env.sh"
n=$1; m=$2; shift 2
python3 scripts/rtxctl.py mode $m >/dev/null 2>&1; sleep 1
(python3 scripts/sdr_test.py capture --freq 433.5 --seconds 7 --rx-gain 10 $S/sv_$n.npy >/dev/null 2>&1 &)
sleep 2.5; "$@" >/dev/null 2>&1; sleep 5.5
