#!/bin/bash
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# sstvrx.sh MODE...: the B210 sends each picture, the radio receives and saves it
. "$(dirname "$0")/env.sh"
r(){ python3 scripts/rtxctl.py "$@"; }
for m in $*; do r mode sstv >/dev/null; r freq 434.5 >/dev/null; sleep 1; b=$(r sstv-list | grep -oE '0[0-9]{4}_[^ ]*bmp' | head -1)
F=434.5 SECONDS_MAX=200 bash $D/sdrwav.sh rx_$m.wav | tail -1 | cut -c1-60 & sleep 15; r sstv-status | tr '\n' ' '; wait $!; sleep 1; echo; echo "$m end: $(r sstv-status | tr '\n' ' ')"
sleep 12; n=$(r sstv-list | grep -oE '0[0-9]{4}_[^ ]*bmp' | head -1); if [ "$n" != "$b" ]; then r sstv-save $S/rxp_$m.png --saved $n | tail -1; else r sstv-save $S/rxp_$m.png | tail -1; echo "$m: not saved by the radio"; fi; done; echo SERIES END
