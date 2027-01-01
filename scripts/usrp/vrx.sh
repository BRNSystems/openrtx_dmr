#!/bin/bash
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# vrx.sh: the B210 plays each kind back on VHF; what the radio makes of it
. "$(dirname "$0")/env.sh"
F=169.4375; r(){ python3 scripts/rtxctl.py "$@"; }
lv(){ r freq $1 >/dev/null; sleep .3; for k in 1 2 3; do r status | awk '/^RSSI/{print $2}'; done | sort -n | sed -n 2p; }
rx(){ n=$1; m=$2; w=$3; r mode $m >/dev/null; u=$(lv 169.4625); q=$(lv $F); [ $((q-u)) -lt 8 ] || { echo "$n: busy ($q/$u), skipped"; return; }
 a=$(date -u +%T); case $w in *.wav) c="fm-tx --freq $F --gain 45 --deviation 3000 $w"; ssh -o BatchMode=yes $USRP_HOST "cd ~/openrtx-usrp; B210_WAIT=30 timeout 60 ./b210-run openrtx python3 sdr_test.py --port B $c >/dev/null 2>&1";; *) ssh -o BatchMode=yes $USRP_HOST "cd ~/openrtx-usrp; B210_WAIT=30 timeout 60 ./b210-run openrtx python3 iqplay.py $w $F 45 2>&1 | grep -E 'rror|played'";; esac
 sleep .5; r screenshot $S/rx_$n.png >/dev/null; sleep 1; echo "$n: $(r events | awk -v a=$a '$2>=a' | head -2 | cut -c12- | tr '\n' ';')"; r key ESC >/dev/null 2>&1; }
r config set selcall_std=2 selcall_rx=1 fm_data_id=1 dtmf_rx=1 same_rx=1 cw_keying=1 >/dev/null
rx dtmf fm v_dtmf.npy; rx sel fm v_sel.npy; rx mdc fm v_mdc.npy; rx same fm tx_same.wav; rx aprs aprs v_aprs.npy; rx poc pocsag v_poc.npy; rx rtty rtty v_rtty.npy; rx m17 m17 v_m17.npy; rx m17v m17 v_m17v.npy; rx dmrv dmr dqv.npy; rx ysf ysf vy2.npy; rx cw cw v_cw.npy
r config set selcall_std=0 selcall_rx=0 fm_data_id=0 same_rx=0 cw_keying=0 >/dev/null; echo VRX END
