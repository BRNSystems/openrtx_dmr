#!/bin/bash
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# vall.sh: every digital mode sent on VHF, captured by the B210; the channel is listened to before each
. "$(dirname "$0")/env.sh"
F=${F:-169.4375}; export F; r(){ python3 scripts/rtxctl.py "$@"; }
one(){ n=$1; s=$2; m=$3; shift 3; r mode $m >/dev/null; r freq $F >/dev/null; sleep .4
 for t in 1 2 3 4 5 6; do q=$(r status | awk '/^RSSI/{print $2}'); [ "${q#-}" -ge 80 ] && break; echo "$n: channel busy ($q dBm), waiting"; sleep 5; done
 [ "${q#-}" -ge 80 ] || { echo "$n: SKIPPED, busy"; return; }
 st=$(r status); echo "$st" | grep -qE "TX +$F" && echo "$st" | grep -qE "power +1 mW" || { echo "$n: SKIPPED, not $F at 1 mW"; return; }
 echo "$n heard before $q dBm: $(GAIN=25 bash $D/air.sh $n $s -- python3 scripts/rtxctl.py "$@" 2>&1 | grep -iE 'power|rror|refus|fail' | tr '\n' ' ')"; }
one v_rtty 7 rtty rtty 1234 "VHF TEST"
one v_sms 6 dmr sms 2319999 "vhf test"
one v_ysf 4 ysf ptt 2
one v_dmrv 4 dmr ptt 2
one v_m17v 4 m17 ptt 2
r config set cw_keying=1 >/dev/null; one v_cw 9 cw cw "VHF TEST"; r config set cw_keying=0 >/dev/null; one v_cwc 9 cw cw "VHF TEST"
one v_hell 9 fm hell "VHF"
r config set selcall_std=2 >/dev/null; one v_sel 4 fm ptt 2; r config set selcall_std=0 mdc_id=1234 mdc_tx=1 >/dev/null; one v_mdc 4 fm ptt 2; r config set mdc_tx=0 >/dev/null
echo VTX END
