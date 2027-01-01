#!/bin/bash
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# vtx.sh NAME SECS MODE cmd...: radio sends on VHF, wav in air/
. "$(dirname "$0")/env.sh"
n=$1; s=$2; m=$3; shift 3; F=${F:-169.4375}
python3 scripts/rtxctl.py mode $m >/dev/null; python3 scripts/rtxctl.py freq $F >/dev/null; sleep .5; echo "== $n: $(F=$F GAIN=25 bash $D/air.sh $n $s -- python3 scripts/rtxctl.py "$@" 2>&1 | grep -iE 'power|rror|refus|fail' | tr '\n' ' ')"
