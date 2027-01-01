#!/bin/bash
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# cap2.sh NAME SECS FREQ cmd..: capture and fetch the npy
. "$(dirname "$0")/env.sh"
n=$1; s=$2; f=$3; shift 3; F=$f GAIN=25 bash $D/air.sh $n $s -- python3 scripts/rtxctl.py "$@" 2>&1 | grep power; scp -q $USRP_HOST:openrtx-usrp/$n.npy $S/
