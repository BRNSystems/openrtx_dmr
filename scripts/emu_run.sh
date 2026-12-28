#!/bin/sh
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Run the Linux emulator headless with a test tone on its microphone
# (emu_tone.py mic; RX has one only after emu_tone.py rx), format its file system and drive it:
#   scripts/emu_run.sh <worktree> <out-dir> <steps...>   (steps: emu_drive.py)
# out-dir inside the repository (e.g. <worktree>/build_logs/emu): the
# devcontainer mounts only the repository.
# Inside the devcontainer, after build_linux is built.
W=$(cd "$1" && pwd); OUT=$(cd "$2" && pwd); shift 2
python3 "$W/scripts/emu_tone.py" mic
cd "$W/build_linux"
# The voice prompts are read from the working directory
ln -sf "$W/voiceprompts.vpc" voiceprompts.vpc
# SDL_AUDIODRIVER=disk writes the speaker to SDL_DISKAUDIOFILE
export SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER="${SDL_AUDIODRIVER:-dummy}"
# Flash and state in the build directory: the container's home is not kept
export XDG_STATE_HOME="$W/build_linux/emu_state"
mkdir -p "$XDG_STATE_HOME"
# Its console reads /tmp/emu_in, written by the emu:CMD steps; the sleep
# holds the FIFO open
rm -f /tmp/emu_in; mkfifo /tmp/emu_in
(sleep 600 > /tmp/emu_in &)
(./openrtx_linux < /tmp/emu_in > "$OUT/emu.log" 2>&1) &
for i in $(seq 1 50); do [ -e /tmp/openrtx_hostlink ] && break; sleep 0.2; done
sleep 2
cd "$W"
# EMU_KEEP_FS=1 keeps the volume of the last run: mounted from boot, as on a
# radio, which what is chosen at boot (the message history) needs
[ "$EMU_KEEP_FS" = 1 ] || python3 scripts/rtxctl.py fs-format --yes >> "$OUT/emu.log" 2>&1
python3 scripts/emu_drive.py "$W" "$OUT" "$@"
pkill openrtx_linux
pkill -f "sleep 600"
rm -f /tmp/emu_in
