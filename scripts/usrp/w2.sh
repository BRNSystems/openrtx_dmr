#!/bin/bash
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
. "$(dirname "$0")/env.sh"
eval "$(sed -n '/^F=/p;/^lv()/p;/^rx()/,/ESC/p' $D/wrx.sh)"
rx poc2 pocsag v_poc.npy; rx sel2 fm v_sel.npy; rx aprs2 aprs aprs1.wav
