#!/bin/bash
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
. "$(dirname "$0")/env.sh"
eval "$(sed -n '/^F=/p;/^lv()/p;/^rx()/,/ESC/p' $D/wrx.sh)"
rx sv1 fm v_sel.npy; rx sv2 fm v_sel.npy; eval "$(declare -f rx | sed 's/169.4625/433.525/')"; F=433.5; rx su1 fm v_sel.npy; rx su2 fm v_sel.npy
