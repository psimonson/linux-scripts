# Security notes

TWIDS is a userspace tripwire and policy-enforcement toolkit, not a kernel
security boundary. Understand its trust model before deploying it.

## Control plane

- Unix socket access: the listener chmods the socket to `0660` and the
  daemon accepts peers whose uid is root or the daemon's own uid (via
  `SO_PEERCRED` on Linux/Android and `getpeereid` where available). Keep the
  socket directory restricted (`/run/twids` is intended for root). Any
  accepted client can change policy, launch programs, install hooks, drop
  connections and read events.
- Windows named pipe ACL restricts access to SYSTEM, Administrators and the
  owning user; treat the pipe as an administrative interface.
- Config files and saved policy should be writable only by the administrator.
  `config.c` parses values defensively and bounds lengths, but malformed files
  are reported rather than partially applied.

## Hook engine

- ELF GOT and PE IAT patching only intercept dynamic import call sites. Static
  binaries, direct syscalls (`syscall(SYS_execve, ...)`), statically linked
  libc, inline assembly, `vfork`/`clone` paths not using the wrapped symbols
  and runtime code generation can bypass hooks.
- The hook library runs inside target processes with their privileges. A
  process that loads it can call `twids_hook_uninstall`, overwrite hooks or
  ignore events; hooks are not self-protecting. A process can also crash or
  misbehave if a wrapper has bugs; keep the hook library and daemon versions
  matched and test before system-wide preload.
- Writing GOT/IAT entries is not atomic across threads. Installing hooks at
  library load (constructor / DllMain) minimizes races, but injecting into a
  busy process via `protect` can race with threads executing the patched
  imports. Avoid runtime injection into security-sensitive or multi-threaded
  processes unless you accept that risk.
- Optional symbols (X11/Wayland/Win32 API depending on loaded modules) are
  skipped when absent. Missing originals for a symbol cause that wrapper to
  fail closed/open according to its implementation; inspect `hook_posix.c` and
  `hook_win32.c` before relying on a specific call.
- On Windows, `CreateRemoteThread`/`LoadLibraryA` injection and `AppInit_DLLs`
  require administrator rights and are commonly monitored/blocked by AV/EDR.
  Use signed/allow-listed binaries in production.
- Denied execution in POSIX wrappers returns `EACCES`/`EPERM`; callers may
  observe different shell exit codes (for example 126 for permission denied).
  A policy deny is not a guarantee that no other process will execute the
  program by another route.

## Connection monitoring

- Linux `/proc` scanning only sees processes visible to the daemon's user;
  root sees all. Sockets created/closed between scans may be missed, and
  short-lived connections can complete before the watcher drops them.
- `SOCK_DESTROY` needs `CAP_NET_ADMIN`; without it the daemon can only log and
  flag violations. On Windows `SetTcpEntry` requires administrator privileges
  and closes only the local TCP entry.
- CIDR matching considers the remote address for protected ports along with
  the local port; review `policy.c` and test with `check-conn`-style behavior
  via `conns`/`events` before enforcing.
- Dropping `drop_ports` connections or protected-port connections from
  unexpected addresses can disrupt management/ADB/remote-desktop access.
  Ensure you keep an out-of-band recovery path and test with `mode = monitor`.

## Privilege and deployment hygiene

- Prefer `twidsctl launch` scoped to specific programs over system-wide
  `/etc/ld.so.preload` or `AppInit_DLLs` during evaluation. Once installed
  globally, a missing/incompatible hook library path can affect all newly
  started dynamic programs; verify the library path exists and keep the
  uninstall command handy.
- On Android, the app cannot obtain root capabilities; embedded daemon
  monitoring is limited to what the app uid can inspect. Standalone
  `twidsd`/`twidsctl` built with `scripts/build-android.sh --with-daemon` are
  intended for rooted or shell (e.g. userdebug) environments.
- Logs and events may contain executable paths, command names, PIDs, UIDs and
  endpoint addresses; treat the log file and socket as sensitive.
- Report security issues privately to the project maintainers rather than in
  public trackers; see `configure.ac` for the placeholder contact used by this
  sample tree.
