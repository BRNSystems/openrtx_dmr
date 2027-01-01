#!/bin/bash
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# aud.sh NPY FREQ OUT: radio's USB audio while the SDR plays NPY
. "$(dirname "$0")/env.sh"
python3 scripts/rtxctl.py freq $2 >/dev/null; sleep .3; python3 scripts/rtxctl.py status | sed -n '1,2p;7,9p' | tr '\n' ' '
c=$(arecord -l | awk '/390|OpenRTX/{gsub(":","",$2);print $2;exit}'); (timeout 9 arecord -q -D plughw:$c,0 -f S16_LE -r 48000 -c 1 -d 8 $S/$3.wav &) ; ssh -o BatchMode=yes $USRP_HOST "cd ~/openrtx-usrp; B210_WAIT=30 timeout 60 ./b210-run openrtx python3 iqplay.py $1 $2 41 2>&1 | tail -1"; sleep 4
