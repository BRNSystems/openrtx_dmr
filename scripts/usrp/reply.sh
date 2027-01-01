#!/bin/bash
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
. "$(dirname "$0")/env.sh"
ssh -o BatchMode=yes $USRP_HOST "cd openrtx-usrp; B210_WAIT=30 timeout 60 ./b210-run openrtx python3 iqplay.py priv.npy 433.5 41 2>&1 | tail -1"
