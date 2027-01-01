#!/bin/bash
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Settings all scripts here read first:
#   USRP_HOST  user@host of the PC with the USRP, reached by ssh with a key
#   USRP_WORK  recordings and logs on this PC, build_logs/usrp if not set
# The scripts run from the top of the repository. D: this directory, S: USRP_WORK
D=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
ROOT=$(git -C "$D" rev-parse --show-toplevel)
cd "$ROOT" || exit 1
[ -n "$USRP_HOST" ] || { echo "Error: set USRP_HOST=user@host, the PC with the USRP"; exit 2; }
export USRP_HOST USRP_WORK="${USRP_WORK:-$ROOT/build_logs/usrp}"
S=$USRP_WORK
mkdir -p "$S/ax" build_logs/air
