#!/bin/sh
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Build every target and run the tests of a worktree, inside the
# devcontainer: scripts/devcontainer.sh scripts/build_all.sh <worktree> [step]
# Logs go to <worktree>/build_logs/<step>; prints ALL OK when all pass.
[ -n "$1" ] || { echo "usage: build_all.sh <worktree> [step]"; exit 2; }
W=$(cd "$1" && pwd)
step=${2:-check}
L=$W/build_logs/$step
mkdir -p "$L"; cd "$W"
fail=0
[ -d build_linux ] && meson setup --reconfigure build_linux >/dev/null 2>&1 || meson setup build_linux >/dev/null
[ -d build_cm4 ] && meson setup --reconfigure build_cm4 >/dev/null 2>&1 || meson setup --cross-file cross_cm4.txt build_cm4 >/dev/null
[ -d build_cm7 ] && meson setup --reconfigure build_cm7 >/dev/null 2>&1 || meson setup --cross-file cross_cm7.txt build_cm7 >/dev/null
meson compile -C build_linux openrtx_linux > "$L"/linux.log 2>&1 || { echo "FAIL linux"; fail=1; }
for t in md3x0 mduv3x0 mduv3x0p mduv3x0_mod mduv3x0p_mod gd77 dm1801 dm1701 md9600 mod17 rt4d cs7000; do
  meson compile -C build_cm4 openrtx_$t > "$L"/$t.log 2>&1 || { echo "FAIL $t"; fail=1; }
done
meson compile -C build_cm7 openrtx_cs7000p > "$L"/cs7000p.log 2>&1 || { echo "FAIL cs7000p"; fail=1; }
meson test -C build_linux > "$L"/test.log 2>&1 || { echo "FAIL tests"; fail=1; }
for t in test_rtxctl test_rtxctl_script test_rtxc_editor test_size_report test_vpc_tool test_companion; do python3 scripts/$t.py > "$L"/$t.log 2>&1 || { echo "FAIL $t"; fail=1; }; done
grep -E "^Ok:|^Fail:" "$L"/test.log
grep -h "warning:" "$L"/*.log | sort -u | head -20 > "$L"/warnings.txt
echo "warnings: $(wc -l < "$L"/warnings.txt)"
[ $fail = 0 ] && echo ALL OK
exit $fail
