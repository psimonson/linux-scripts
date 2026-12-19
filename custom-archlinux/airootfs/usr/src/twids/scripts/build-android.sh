#!/bin/sh
# TWIDS - build native Android libraries (and optionally twidsd/twidsctl)
# with the Android NDK.  Requires ndk-build in PATH or ANDROID_NDK_HOME.
# Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
#
# Usage: scripts/build-android.sh [--with-daemon] [ndk-build args...]
#   --with-daemon   also build the standalone twidsd and twidsctl binaries
set -eu

TOP="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
JNI="$TOP/android/app/src/main/jni"
DAEMON=0

if [ "${1:-}" = "--with-daemon" ]; then
    DAEMON=1
    shift
fi

if ! command -v ndk-build >/dev/null 2>&1; then
    for cand in \
        "${ANDROID_NDK_HOME:-}" \
        "${ANDROID_NDK_ROOT:-}" \
        "${ANDROID_NDK:-}" \
        "${ANDROID_HOME:-}/ndk"/* \
        "${ANDROID_SDK_ROOT:-}/ndk"/* \
        "$HOME/Android/Sdk/ndk"/*; do
        if [ -n "$cand" ] && [ -x "$cand/ndk-build" ]; then
            PATH="$cand:$PATH"
            export PATH
            break
        fi
    done
fi

if ! command -v ndk-build >/dev/null 2>&1; then
    echo "build-android: ndk-build not found." >&2
    echo "Set ANDROID_NDK_HOME to an installed Android NDK (r25+ recommended)." >&2
    exit 1
fi

if [ "$DAEMON" -eq 1 ]; then
    set -- NDK_PROJECT_PATH=null APP_BUILD_SCRIPT="$JNI/Android.mk" \
        NDK_APPLICATION_MK="$JNI/Application.mk" \
        TWIDS_ANDROID_DAEMON=1 "$@"
else
    set -- NDK_PROJECT_PATH=null APP_BUILD_SCRIPT="$JNI/Android.mk" \
        NDK_APPLICATION_MK="$JNI/Application.mk" "$@"
fi

cd "$TOP/android/app/src/main"
ndk-build "$@"
echo
echo "Android native build complete: $TOP/android/app/src/main/libs/<abi>/"
echo "  libtwids.so  libtwidshook.so  libtwidsjni.so"
if [ "$DAEMON" -eq 1 ]; then
    echo "  plus twidsd / twidsctl executables (for rooted or shell use)"
fi
echo "For the APK run: cd android && gradle wrapper && ./gradlew assembleDebug"
