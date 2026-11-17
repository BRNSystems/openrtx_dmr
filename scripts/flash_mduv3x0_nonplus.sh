#!/usr/bin/env bash
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Build and flash the firmware for the MD-UV380 / MD-UV390 (not the Plus).
# Options pass through to build_flash_mduv3x0.sh:
#   --build-only   build without flashing
#   --debug        ENABLE_STDIO build, diagnostics on /dev/ttyACM0
#   --mod          build for a radio with the MCU audio mod (mduv3x0_mod)

set -euo pipefail

target=mduv3x0
args=()

for arg in "$@"; do
    case "$arg" in
        --mod)
            target=mduv3x0_mod
            ;;
        --help|-h)
            printf 'Usage: %s [--build-only] [--debug] [--mod]\n' "$0"
            exit 0
            ;;
        *)
            args+=("$arg")
            ;;
    esac
done

exec "$(dirname "${BASH_SOURCE[0]}")/build_flash_mduv3x0.sh" \
    ${args[@]+"${args[@]}"} "$target"
