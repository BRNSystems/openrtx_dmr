gi#!/usr/bin/env bash
set -euo pipefail

usage()
{
    printf 'Usage: %s [--build-only] [mduv3x0|mduv3x0_mod|mduv3x0p|mduv3x0p_mod]\n' "$0"
}

target=mduv3x0p
build_only=false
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

docker run --rm -v "$root:/src" -w /src "$image" \
    bash -e -c 'if [ ! -f build_cm4/build.ninja ]; then
        meson setup --cross-file cross_cm4.txt build_cm4
    fi
    meson compile -C build_cm4 "$1"' -- "$firmware"

if ! "$build_only"; then
    docker run --rm --privileged -v /dev/bus/usb:/dev/bus/usb \
        -v "$root:/src" -w /src "$image" \
        radio_tool -d 0 -f -i "build_cm4/$firmware"
fi