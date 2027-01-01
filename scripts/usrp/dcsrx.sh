#!/bin/bash
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# dcsrx.sh RXTONE WAV..: what opens the squelch
. "$(dirname "$0")/env.sh"
python3 scripts/rtxctl.py config set vfo_b.rx_tone=$1 >/dev/null; t=$1; shift
for w in $*; do a=$(date -u +%T); bash $D/sdrwav.sh $w.wav >/dev/null; sleep 1; echo "$t, sent $w ($a): $(python3 scripts/rtxctl.py events | awk -v a=$a '$2>=a' | tr '\n' ';')"; done
