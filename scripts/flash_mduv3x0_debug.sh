#!/usr/bin/env bash
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Build and flash the debug (ENABLE_STDIO) firmware. Defaults to the MD-UV380
# Plus; takes the same options and target as build_flash_mduv3x0.sh, e.g.
#   flash_mduv3x0_debug.sh mduv3x0
# Diagnostics come out on the USB serial port, /dev/ttyACM0, between the host
# link's frames: read them with scripts/rtxctl.py console.

set -euo pipefail

exec "$(dirname "${BASH_SOURCE[0]}")/build_flash_mduv3x0.sh" --debug "$@"
