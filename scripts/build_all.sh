#!/bin/sh
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Build every target and run the tests of a worktree, inside the
# devcontainer: scripts/devcontainer.sh scripts/build_all.sh <worktree> [step]
# Logs go to <worktree>/build_logs/<step>; prints ALL OK when all pass.
# BUILD_CM4 names another directory than build_cm4 for the Cortex-M4 targets.
[ -n "$1" ] || { echo "usage: build_all.sh <worktree> [step]"; exit 2; }
W=$(cd "$1" && pwd)
step=${2:-check}
B4=${BUILD_CM4:-build_cm4}
L=$W/build_logs/$step
mkdir -p "$L"; cd "$W"
fail=0
# Three build directories at once share the processors
J=$(( ($(nproc) + 2) / 3 ))
CM4="md3x0 mduv3x0 mduv3x0p mduv3x0_mod mduv3x0p_mod gd77 dm1801 dm1701 md9600 mod17 rt4d cs7000"

setup() { # <build dir> [meson options]
  d=$1; shift
  if [ -d "$d" ]; then meson setup --reconfigure "$d"; else meson setup "$@" "$d"; fi > "$L/setup_$d.log" 2>&1 || echo "FAIL setup $d"
}

build_linux() {
  setup build_linux
  meson compile -C build_linux -j "$J" openrtx_linux > "$L"/linux.log 2>&1 || echo "FAIL linux"
  meson test -C build_linux > "$L"/test.log 2>&1 || echo "FAIL tests"
}

# All targets in one go; one that fails does not stop the others (-k 0)
build_cm4() {
  setup "$B4" --cross-file cross_cm4.txt
  ninja -C "$B4" -j "$J" -k 0 $(for t in $CM4; do echo openrtx_$t; done) > "$L"/cm4.log 2>&1 && return
  for t in $CM4; do
    meson compile -C "$B4" openrtx_$t > "$L"/$t.log 2>&1 || echo "FAIL $t"
  done
}

build_cm7() {
  setup build_cm7 --cross-file cross_cm7.txt
  meson compile -C build_cm7 -j "$J" openrtx_cs7000p > "$L"/cs7000p.log 2>&1 || echo "FAIL cs7000p"
}

scripts_tests() {
  for t in test_rtxctl test_rtxctl_rigctld test_rtxctl_igate test_rtxctl_script test_rtxctl_demo test_rtxc_editor test_size_report test_vpc_tool test_make_map test_companion test_tle_select test_printf_formats; do
    python3 scripts/$t.py > "$L"/$t.log 2>&1 || echo "FAIL $t"
  done
}

# Fresh directories clone the subprojects: one at a time, before the rest
[ -d build_linux ] || setup build_linux
rm -f "$L"/*.fails
for part in build_linux build_cm4 build_cm7 scripts_tests; do
  $part > "$L/$part.fails" 2>&1 &
done
wait
cat "$L"/*.fails
grep -q FAIL "$L"/*.fails && fail=1
grep -E "^Ok:|^Fail:" "$L"/test.log
grep -h "warning:" "$L"/*.log | sort -u | head -20 > "$L"/warnings.txt
echo "warnings: $(wc -l < "$L"/warnings.txt)"
[ $fail = 0 ] && echo ALL OK
exit $fail
