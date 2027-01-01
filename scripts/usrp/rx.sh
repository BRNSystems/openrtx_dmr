#!/bin/bash
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
. "$(dirname "$0")/env.sh"
for g in "$@"; do
 timeout 17 python3 -u scripts/rtxctl.py spy > $S/spy_$g.txt 2>&1 & p=$!
 ssh -o BatchMode=yes $USRP_HOST "cd ~/openrtx-usrp && B210_WAIT=20 ./b210-run openrtx timeout 30 sh -c 'python3 dmrtx.py sms.npz -352 $g 2 && python3 dmrtx.py voice.npz -352 $g 1' 2>&1 | grep -E 'sent|rror|busy'"
 kill $p 2>/dev/null; wait $p 2>/dev/null; echo "== gain $g: $(wc -l < $S/spy_$g.txt) lines"; cut -c1-170 $S/spy_$g.txt | head -26
 [ $(wc -l < $S/spy_$g.txt) -gt 3 ] && break
done
