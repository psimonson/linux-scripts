# Android

## Native NDK build

`android/app/src/main/jni/Android.mk` builds:

- `libtwids.so` - core library using the POSIX/Linux backends.
- `libtwidshook.so` - POSIX hook library for in-process `dlopen` or
  `LD_PRELOAD` (root/shell contexts).
- `libtwidsjni.so` - JNI bridge plus embedded `twidsd` daemon
  (`twids_jni.c`, `main.c`, `daemon.c`, `handlers.c`, `connwatch.c`,
  `launch_posix.c`, `daemonize.c`, compiled with `TWIDS_NO_DAEMON_MAIN`).

`Application.mk` targets `arm64-v8a`, `armeabi-v7a` and `x86_64` with
`android-24` and no C++ STL. Build with the NDK directly:

```sh
scripts/build-android.sh
# or, additionally building twidsd/twidsctl executables:
scripts/build-android.sh --with-daemon
```

The script finds `ndk-build` via `PATH` or `ANDROID_NDK_HOME`/`ANDROID_SDK`/
`ANDROID_SDK_ROOT` NDK directories. Output goes to
`android/app/src/main/libs/<abi>/` (and `obj/`).

## Gradle app

`android/` is a standard Android Gradle application (AGP 8.2.2, compileSdk 34):

```sh
cd android
gradle wrapper --gradle-version 8.4   # create wrapper once if needed
./gradlew assembleDebug
```

The wrapper points `externalNativeBuild.ndkBuild` at
`src/main/jni/Android.mk`. Set `android.ndkVersion` in `app/build.gradle` or
install an NDK that AGP selects. The app package is `com.example.twids`.

### UI and JNI bridge

`MainActivity` has buttons to start/stop the daemon, show status, events,
connections and hooks, run the GOT self-test, and install hooks into the app
process. `TwidsNative` exposes:

- `startDaemon(configPath, socketPath, logPath)` / `stopDaemon()` /
  `isRunning()` - run `twidsd_run_embedded()` on a background pthread.
- `version()`, `engineName()`, `selfTest()` - build/engine info and GOT
  self-test.
- `request(socketPath, tokens)` - open a client connection, send a tokenized
  request, return response text or `ERROR: ...`.
- `installSelfHooks(hookLibPath, socketPath)` - sets `TWIDS_SOCKET` and
  `dlopen()`s `libtwidshook.so` into the app process, installing GOT hooks for
  exec/fork/spawn/system/popen and GUI entry points present in the process.

`TwidsService` is an optional foreground service (`dataSync` type on API 34+)
that keeps the embedded daemon alive with a notification; Android 13+
notification permission is declared in the manifest. The UI writes a
generated `twids.conf` in the app files directory with mode `monitor`, loopback
allow-list and protected ports `22,23,5555,5037`.

### Paths and limits

- Defaults compiled into the library for `__ANDROID__`: socket
  `/data/local/tmp/twidsd.sock`, config `/data/local/tmp/twids.conf`, pidfile
  `/data/local/tmp/twidsd.pid`. The app overrides these with paths inside its
  private files directory.
- The app runs as an unprivileged uid: it can inspect its own process and
  whatever `/proc/net/tcp*` exposes, but `SOCK_DESTROY` and system-wide
  `/etc/ld.so.preload` are unavailable. `install-hooks` intentionally returns
  an error on Android; use `dlopen` self-hooks, root `twidsctl launch`, or a
  rooted shell build.
- Hook events generated inside the app go to the embedded daemon via the
  `TWIDS_SOCKET` path passed to `installSelfHooks`/`launch`.
