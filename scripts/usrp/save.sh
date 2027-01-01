#!/bin/bash
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
. "$(dirname "$0")/env.sh"
r() { python3 scripts/rtxctl.py "$@"; }
one() { m=$1; shift; r mode $m >/dev/null; [ $m = dmr ] && r dmr --cc 1 --ts 1 >/dev/null; sleep 2; r events read --count 1 > $S/ev0; r crash > $S/tr0
 ssh -o BatchMode=yes $USRP_HOST "cd ~/openrtx-usrp && B210_WAIT=60 ./b210-run openrtx timeout 40 $* 2>&1 | grep -E 'sent|rror|busy' | tail -1" >/dev/null
 sleep 1.5; echo "== $m $*: $(r events read --count 3 | diff - $S/ev0 | grep '^<' | head -3 | tr '\n' '|')"; }
. $1
