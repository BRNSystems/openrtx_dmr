#!/bin/bash
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# deploy.sh: copy what runs beside the USRP to ~/openrtx-usrp of USRP_HOST.
# Replaces files of the same name there; recordings stay.
. "$(dirname "$0")/env.sh"
ssh -o BatchMode=yes "$USRP_HOST" mkdir -p openrtx-usrp || exit 1
cd "$D" && scp -q -o BatchMode=yes ../sdr_test.py b210-run \
    an.py bursts.py dmrtx.py iqplay.py iqtx.py lead.py lvl.py \
    mkrep.py occ.py off.py ports.py shift.py steps.py subiq.py \
    sw3.py sweep.py tl.py txrx.py txrxiq.py which.py \
    "$USRP_HOST:openrtx-usrp/" && echo "copied to $USRP_HOST"
