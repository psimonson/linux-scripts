#!/bin/sh
# TWIDS - cross-compile for Windows with MinGW-w64.
# Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
#
# Usage: scripts/build-windows.sh [host-triplet] [extra configure args...]
# Example: scripts/build-windows.sh x86_64-w64-mingw32 --prefix=/opt/twids
set -eu

HOST="${1:-x86_64-w64-mingw32}"
if [ $# -gt 0 ]; then
    shift
fi

TOP="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
BUILD="${TWIDS_WINDOWS_BUILD:-$TOP/build-windows-$HOST}"

if ! command -v "$HOST-gcc" >/dev/null 2>&1; then
    echo "build-windows: '$HOST-gcc' not found." >&2
    echo "Install a MinGW-w64 cross toolchain (e.g. gcc-mingw-w64-x86-64)" >&2
    echo "or run this script from an MSYS2 MinGW shell with HOST unset" >&2
    echo "and use an in-tree './configure && make' instead." >&2
    exit 1
fi

mkdir -p "$BUILD"
cd "$BUILD"
if [ ! -f Makefile ] || [ "$TOP/configure.ac" -nt Makefile ]; then
    "$TOP/configure" --host="$HOST" --enable-hook "$@"
fi
make -j"${JOBS:-4}"
echo
echo "Windows build complete in $BUILD"
echo "  daemon : $BUILD/src/twidsd/twidsd.exe"
echo "  client : $BUILD/src/twidsctl/twidsctl.exe"
echo "  hook   : $BUILD/src/twidshook/.libs/libtwidshook.dll"
echo "Copy the three binaries/DLLs plus libtwids DLL into one directory,"
echo "then run twidsd --install-service from an elevated prompt."
