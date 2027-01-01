#!/bin/bash
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
. "$(dirname "$0")/env.sh"
r() { python3 scripts/rtxctl.py "$@"; }
one() { m=$1; shift; r mode $m >/dev/null; sleep 0.4; r events read --count 1 > $S/ev0
 ssh -o BatchMode=yes $USRP_HOST "cd ~/openrtx-usrp && B210_WAIT=60 ./b210-run openrtx timeout 40 $* 2>&1 | grep -E 'sent|rror|busy|baud|gain' | tail -1"
 sleep 1.2; echo "== $m"; r events read --count 3 | diff - $S/ev0 | grep '^<' | head -3; }
"$@"
