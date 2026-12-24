#!/bin/sh
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Run a command in the OpenRTX devcontainer as the calling user, with the
# repository (and its worktrees, under .claude/worktrees) mounted at the
# same path.
#   scripts/devcontainer.sh sh -c "cd <worktree> && meson compile -C build_linux openrtx_linux"
ROOT=$(cd "$(git rev-parse --git-common-dir)/.." && pwd)
exec docker run --rm -v "$ROOT:$ROOT" -e HOME=/tmp \
    ghcr.io/openrtx/openrtx-devcontainer:latest \
    sh -c 'u=$0; g=$1; shift; chmod o+x /root &&
           exec setpriv --reuid="$u" --regid="$g" --clear-groups "$@"' \
    "$(id -u)" "$(id -g)" "$@"
