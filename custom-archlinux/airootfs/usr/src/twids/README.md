# TWIDS - Trip Wire Intrusion Detect System

TWIDS is a small C89 system service that watches what processes execute, what
displays they open and which TCP connections they make, and can enforce a
policy by denying exec/spawn calls and tearing down disallowed connections.
It consists of:

- **`twidsd`** - the daemon. It owns the policy, event log and connection
  table, serves the control protocol over a local IPC endpoint and monitors
  connections in a background thread.
- **`twidsctl`** - the command line client. It queries status/events/policy,
  changes policy, saves the configuration, launches monitored programs and
  requests connection drops.
- **`libtwids`** - shared core: framing protocol, configuration, policy
  matching, bounded event log, connection table, client API and the GOT/IAT
  hook engine.
- **hook library (`libtwidshook`)** - preloaded (Linux/Android) or injected
  (Windows) into target processes. It patches ELF GOT / PE IAT entries for
  `exec*`, `fork`, `posix_spawn*`, `system`, `popen`, display open/close and
  reports events / asks for a verdict before each call.
- **Android NDK app** - a native Android application in `android/` that embeds
  `twidsd` through JNI, ships the hook library as a native module and exposes
  status/events/connections/self-test controls.

The code is strict C89 (`-std=c89 -pedantic`) and uses one platform abstraction
layer (`include/twids/platform.h`). Autotools builds Linux; the same sources
are used for Windows (MinGW) and Android (NDK). See `docs/` for details.

## Building on Linux / Unix

Requirements: a C89 compiler (gcc/clang), `make`, `autoconf`, `automake`,
`libtool`, and headers for the platform (`linux/sock_diag.h` enables
connection dropping with `SOCK_DESTROY`; without it enumeration still works).

```sh
autoreconf -fi
./configure --enable-werror
make -j4
make check
sudo make install
```

Installed paths by default:

- `/usr/local/sbin/twidsd`
- `/usr/local/bin/twidsctl`
- `/usr/local/lib/twids/libtwidshook.so`
- `/usr/local/etc/twids.conf` (example: `config/twids.conf.example`)
- `/run/twids/twidsd.sock` and `/run/twids/twidsd.pid`

Configure-time options include `--with-socket-path=PATH`,
`--with-config-path=PATH`, `--prefix=...`, `--enable-debug`,
`--disable-hook` and `--enable-werror`.

## Quick start

```sh
sudo install -d /run/twids
sudo cp config/twids.conf.example /etc/twids.conf
sudo vi /etc/twids.conf

# Foreground for a first try:
sudo ./src/twidsd/twidsd -f -c config/twids.conf -s /tmp/twidsd.sock

# In another shell:
twidsctl --socket /tmp/twidsd.sock status
twidsctl --socket /tmp/twidsd.sock policy
twidsctl --socket /tmp/twidsd.sock launch /bin/sh -c 'id'
twidsctl --socket /tmp/twidsd.sock events 50
twidsctl --socket /tmp/twidsd.sock conns
twidsctl --socket /tmp/twidsd.sock shutdown
```

Run `twidsctl --help` for the full command list. Common commands:

| Command | Purpose |
| --- | --- |
| `status`, `version`, `policy`, `hooks` | Inspect daemon state |
| `events [n]`, `events-since <seq> [n]`, `cursor` | Retrieve event history / poll |
| `watch` | Follow new events by polling `events-since` |
| `conns`, `drop <id\|all>` | View tracked connections or drop them |
| `policy-set <key> <value>` | Change configuration live |
| `policy-save`, `reload` | Persist or reload configuration |
| `check-exec <path> [argv0] [comm] [pid] [ppid]` | Evaluate exec policy (exit 0 allow, 2 deny) |
| `launch <program> [args...]` | Start a program with the hook library preloaded |
| `install-hooks`, `uninstall-hooks` | Enable/disable system-wide preload/injection |
| `protect <pid>` | Inject the hook library into a running process (Windows) |
| `shutdown` | Stop the daemon |

## Policy overview

Configuration is `key = value` lines; see `config/twids.conf.example`.

- `mode = monitor|enforce`. In `monitor`, violations are logged and flagged
  only. In `enforce`, hooks refuse denied exec/spawn calls and (with
  `auto_drop = 1`) the daemon drops disallowed connections.
- `allow_exec` / `deny_exec`: comma-separated executable paths or shell
  wildcard patterns (`*`, `?`). `allow_exec` is an allow-list when non-empty;
  `deny_exec` is checked after it. Hooks consult the daemon before exec.
- `allow_cidrs`: comma-separated IPv4/IPv6 CIDRs allowed to reach protected
  ports. `protect_ports` and `drop_ports` are comma-separated ports or
  `low-high` ranges. Local/loopback connections are evaluated the same way.
- `watch_exec`, `watch_gui`, `watch_conns` toggle watchers; `history` bounds the
  in-memory event log; `interval_ms` sets the connection scan period.

Policy changes via `policy-set` are immediate for daemon checks and hooks that
ask the daemon. Use `policy-save` to write them back to the active config file
and `reload` to re-read it from disk.

## Connection monitoring and dropping

The connection watcher thread periodically enumerates TCP sockets:

- Linux/Android: `/proc/net/tcp`, `/proc/net/tcp6` plus `/proc/<pid>/fd`
  inode mapping to attribute sockets to PIDs, with `SOCK_DESTROY` netlink
  messages used to reset/blocks unmatched connections when permitted.
- Windows: `GetExtendedTcpTable` for TCP table state and owning PID, and
  `SetTcpEntry` to delete denied connections.

Denied connections are recorded in the connection table and event log; in
enforce mode with `auto_drop`, they are closed after `drop_grace_ms`. Dropping
an arbitrary socket's TCP connection on Linux requires `CAP_NET_ADMIN`/root.
On Android, unprivileged apps can enumerate only what `/proc` exposes and
cannot drop sockets; use root/shell builds for that.

## Hook library and deployment

On Unix, the ELF GOT engine (`src/libtwids/got_elf.c`) walks loaded objects
with `dl_iterate_phdr`, patches matching PLT/GOT relocations, saves original
slots for uninstall, and resolves originals via `dlsym(RTLD_NEXT)` (with a
`libc`/GUI fallback for `dlopen`-loaded usage). On Windows, the IAT engine
(`src/libtwids/got_iat.c`) walks import descriptors of loaded modules and
replaces matching slots with `VirtualProtect`.

Deployment options:

- `twidsctl launch <program>`: daemon starts the program with `LD_PRELOAD`
  pointing at the hook library and `TWIDS_SOCKET` pointing at its endpoint
  (Windows: `CreateProcess` + remote `LoadLibraryA` injection).
- `twidsctl install-hooks`: appends the hook library to `/etc/ld.so.preload`
  (Linux) or configures `AppInit_DLLs` (Windows). Requires root/administrator;
  `uninstall-hooks` reverses it.
- `twidsctl protect <pid>`: injects the hook DLL into a running Windows
  process. On Linux/Android process injection is not implemented; use
  `launch` or the preload mechanism.

Hooks report events to the daemon (`TWIDS_SOCKET` env or compiled default)
and query `check-exec` verdicts, so deny rules take effect inside monitored
processes. Hook wrapper return behavior for denied calls: `exec*` sets
`EACCES`/returns -1, `fork` sets `EPERM`/returns -1, etc.

## Windows

Sources for the Windows platform layer, named-pipe IPC, IAT engine, launch
injection, SCM service and hook DLL live alongside the POSIX sources and are
selected by `configure --host=mingw...` or by the NDK-style build. With a
MinGW-w64 toolchain installed:

```sh
scripts/build-windows.sh x86_64-w64-mingw32
```

On Windows the daemon supports `--install-service`, `--remove-service` and
`--service` (Service Control Manager entry point). The default endpoint is
`\\.\pipe\twidsd` and the hook is `libtwidshook.dll`. See `docs/windows.md`.

## Android

The `android/` directory contains a complete Gradle/NDK sample app with an
embedded daemon (JNI), foreground keep-alive service and native hook library.
Build with the Android SDK/NDK:

```sh
cd android
gradle wrapper --gradle-version 8.4   # once, if no wrapper is present
./gradlew assembleDebug
```

or build the native pieces directly from `scripts/build-android.sh` (pass
`--with-daemon` to also produce `twidsd` and `twidsctl` executables for
rooted/shell deployment). See `docs/android.md`.

## Tests

`make check` runs:

- `tests/run_tests` - unit tests for protocol framing, config, policy,
  event log, connection table and hook-engine self-test.
- `tests/twids_integration.sh` (POSIX) - starts a foreground daemon, exercises
  IPC/status/policy/events/connections, and verifies that `launch` preloads
  the hook library, produces hook-generated fork/exec/exit events and denies
  a forbidden exec inside the launched shell with exit status 126.

## Security notes and limitations

- The Unix socket and Windows named pipe are the control plane. On Unix the
  socket is mode `0660` and the daemon only accepts root or its own uid as
  clients; restrict the socket directory as well. On Windows the pipe ACL
  allows SYSTEM, Administrators and the owning user.
- `/etc/ld.so.preload` and `AppInit_DLLs` affect every dynamically linked
  process and can destabilize systems if the hook library is missing or
  incompatible. Test with `launch` first and keep a recovery path.
- GOT/IAT patching only covers dynamically linked imports resolved through
  the GOT/IAT. Direct syscalls, static binaries, `vfork`/`clone` in some
  libc implementations and statically linked runtimes are not intercepted.
- The hook engine is cooperative userspace instrumentation, not a kernel
  sandbox. A determined local attacker with ptrace/root privileges can bypass
  or disable it. Combine with OS-level hardening.
- Original slot resolution uses `dlsym(RTLD_NEXT)`; symbols absent from a
  process are skipped. Patching multi-threaded processes while other threads
  execute can race with the patched call sites.
- Windows and Android builds require their respective toolchains and were
  not compile-tested in the Linux-only build environment where this tree was
  authored; review platform-specific sources before production deployment.

## Layout

```
include/twids/        public headers (platform, protocol, config, policy, got, ...)
src/libtwids/         core library + POSIX/Windows/Linux backends
src/twidsd/           daemon (main, handlers, watcher, launch, service, daemonize)
src/twidsctl/         command line client and output formatting
src/twidshook/        POSIX and Windows hook libraries
tests/                unit tests and integration script
config/               example configuration
scripts/              Windows and Android build helpers
android/              Android NDK/Gradle app and JNI bridge
docs/                 architecture, protocol, platform and security notes
```
