#!/bin/sh
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Run the Linux emulator headless, format its file system and drive it:
#   scripts/emu_run.sh <worktree> <out-dir> <steps...>   (steps: emu_drive.py)
# out-dir inside the repository (e.g. <worktree>/build_logs/emu): the
# devcontainer mounts only the repository.
# Inside the devcontainer, after build_linux is built.
W=$(cd "$1" && pwd); OUT=$(cd "$2" && pwd); shift 2
cd "$W/build_linux"
export SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy
(sleep 600 | ./openrtx_linux > "$OUT/emu.log" 2>&1) &
for i in $(seq 1 50); do [ -e /tmp/openrtx_hostlink ] && break; sleep 0.2; done
sleep 2
cd "$W"
python3 scripts/rtxctl.py fs-format --yes >> "$OUT/emu.log" 2>&1
python3 scripts/emu_drive.py "$W" "$OUT" "$@"
pkill openrtx_linux
