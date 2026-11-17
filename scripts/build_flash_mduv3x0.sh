#!/usr/bin/env bash
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Build an MD-UV3x0 firmware in the devcontainer and flash it with radio_tool.
# --debug builds with ENABLE_STDIO, in build_cm4_debug: diagnostics on the USB
# serial port (/dev/ttyACM0).

set -euo pipefail

usage()
{
    printf 'Usage: %s [--build-only] [--debug] [mduv3x0|mduv3x0_mod|mduv3x0p|mduv3x0p_mod]\n' "$0"
}

target=mduv3x0p
build_only=false
debug=false
target_set=false

for arg in "$@"; do
    case "$arg" in
        --help|-h)
            usage
            exit 0
            ;;
        --build-only)
            build_only=true
            ;;
        --debug)
            debug=true
            ;;
        mduv3x0|mduv3x0_mod|mduv3x0p|mduv3x0p_mod)
            if "$target_set"; then
                usage >&2
                exit 2
            fi
            target=$arg
            target_set=true
            ;;
        *)
            usage >&2
            exit 2
            ;;
    esac
done

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
image=ghcr.io/openrtx/openrtx-devcontainer:latest
firmware="openrtx_${target}_wrap"

if "$debug"; then
    build_dir=build_cm4_debug
    # Kept next to the build directory: meson reads it again on reconfigure
    cross_file=build_cm4_debug_cross.txt
else
    build_dir=build_cm4
    cross_file=cross_cm4.txt
fi

docker run --rm -v "$root:/src" -w /src "$image" \
    bash -e -c '
    build_dir=$1
    cross_file=$2
    firmware=$3

    if [ "$build_dir" = build_cm4_debug ]; then
        sed -e "s/^c_args      = \[/c_args      = [ '"'"'-DENABLE_STDIO'"'"',/" \
            -e "s/^cpp_args    = \[/cpp_args    = [ '"'"'-DENABLE_STDIO'"'"',/" \
            cross_cm4.txt > "$cross_file.new"
        if [ "$(grep -c ENABLE_STDIO "$cross_file.new")" -ne 2 ]; then
            echo "Error: could not add ENABLE_STDIO to cross_cm4.txt" >&2
            exit 1
        fi
        # Rewrite only on change, so meson does not reconfigure every time
        if cmp -s "$cross_file.new" "$cross_file"; then
            rm "$cross_file.new"
        else
            mv "$cross_file.new" "$cross_file"
        fi

        # A directory set up with another cross file cannot be reused
        if [ -f "$build_dir/build.ninja" ] &&
           ! grep -q "$cross_file" "$build_dir/meson-private/cmd_line.txt"; then
            rm -rf "$build_dir"
        fi
    fi

    if [ ! -f "$build_dir/build.ninja" ]; then
        meson setup --cross-file "$cross_file" "$build_dir"
    fi
    meson compile -C "$build_dir" "$firmware"' \
    -- "$build_dir" "$cross_file" "$firmware"

if ! "$build_only"; then
    docker run --rm --privileged -v /dev/bus/usb:/dev/bus/usb \
        -v "$root:/src" -w /src "$image" \
        radio_tool -d 0 -f -i "$build_dir/$firmware"

    if "$debug"; then
        printf 'Diagnostics: scripts/rtxctl.py console, once the radio has booted\n'
    fi
fi
