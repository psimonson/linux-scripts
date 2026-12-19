# TWIDS Android NDK app

This directory contains a native Android application that embeds the `twidsd`
daemon in the app process through a JNI bridge and ships the GOT hook library
as a native module.

## Layout

- `app/src/main/jni/Android.mk` – builds `libtwids.so`, `libtwidshook.so`,
  `libtwidsjni.so` (and optionally `twidsd`/`twidsctl` executables).
- `app/src/main/jni/twids_jni.c` – JNI bridge: embeds `twidsd`, forwards IPC
  requests, runs the GOT self-test and `dlopen()`s the hook library into the
  app process.
- `app/src/main/java/com/example/twids/` – `MainActivity`, `TwidsNative`,
  foreground keep-alive `TwidsService` and setup helpers.
- `app/src/main/res/` – layout and strings.

## Build

Requirements: Android SDK with platform 34 and an NDK (r25+ recommended),
plus Gradle 8.x.

```sh
cd android
gradle wrapper --gradle-version 8.4   # once, if no wrapper jar is present
./gradlew assembleDebug
```

Set `ANDROID_HOME`/`ANDROID_SDK_ROOT` and install NDK via SDK Manager. The
build file lets the Android Gradle Plugin pick the installed NDK; set
`android.ndkVersion` in `app/build.gradle` if multiple NDKs are installed.

To build the standalone command line binaries with the NDK directly:

```sh
../scripts/build-android.sh
```

## Behaviour and limits

- The daemon runs inside the app's own process (uid of the app). It can watch
  app connections using `/proc/net/tcp*`; dropping sockets requires
  `CAP_NET_ADMIN`/root and is normally unavailable to an unprivileged app.
- `Hook this app` sets `TWIDS_SOCKET` to the app daemon's unix socket and
  `dlopen()`s `libtwidshook.so`, installing GOT hooks for `exec*`, `fork`,
  `posix_spawn`, `system`, `popen` and X11/Wayland entry points that exist in
  the process. The hook events are delivered to the embedded daemon.
- System-wide `/etc/ld.so.preload` deployment is not available on Android;
  use the in-app hook or `twidsctl launch` (rooted/shell builds).
