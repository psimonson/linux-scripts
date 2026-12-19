# TWIDS architecture

## Components

```
                     +-----------------------------+
  twidsctl  <------> |  twidsd (daemon)            |
  (libtwids client)  |  - IPC server, one thread   |
                     |    per client (max 32)      |
                     |  - policy + config          |
                     |  - bounded event log        |
                     |  - connection table         |
                     |  - conn watcher thread      |
                     +------+---------------+------+
                            |               |
                   check-exec IPC       scans /proc/net/tcp*
                            |               |
                     hook library     OS connection table
                     (preloaded/injected)  (SOCK_DESTROY / SetTcpEntry)
                            |
                 target processes (exec/fork/GUI hooks)
```

### Core library (`src/libtwids`)

- **Platform layer** (`include/twids/platform.h`): socket types, mutexes,
  sleep/clock helpers, process/uid helpers, path and string utilities. Windows
  and POSIX implementations live in `platform_win32.c` / `platform_posix.c`.
- **Framing protocol** (`protocol.c`): fixed 16-byte network-order header plus
  payload; NUL-separated request tokens, `key=value` event lines, free-form
  response text. See `protocol.md`.
- **IPC transport** (`ipc_unix.c` / `ipc_win32.c`): AF_UNIX stream socket
  (Unix/Android) or duplex named pipe (Windows) with timeouts, non-blocking
  connect and peer credential checks where available.
- **Configuration** (`config.c`): defaults, parser, formatter, live key setter
  and save. Keys are listed in `config/twids.conf.example`.
- **Policy** (`policy.c`): builds compact rule sets from config. Exec rules
  use path/wildcard patterns; connection rules evaluate CIDR and port ranges.
- **Event log** (`eventlog.c`): fixed-capacity ring buffer of single-line
  `key=value` events with monotonic sequence numbers for `events-since`.
- **Connection table** (`conns.c` + backend): tracks connection state,
  owning PID/comm/uid, verdict and timestamps; expires stale entries.
  Backends: `conns_linux.c` (`/proc/net/tcp{,6}`, inode→pid, `SOCK_DESTROY`
  netlink) and `conns_win32.c` (`GetExtendedTcpTable`, `SetTcpEntry`).
- **Hook engine** (`got_elf.c` / `got_iat.c`): installs replacements into ELF
  GOT/PLT slots or PE import tables, records original slots and supports
  uninstall/self-test.

### Daemon (`src/twidsd`)

- `main.c`: CLI option parsing, config validation (`--check-config`),
  self-test, normal run and `twidsd_run_embedded()` used by Android. Includes
  a `main()` wrapper unless compiled with `TWIDS_NO_DAEMON_MAIN`.
- `daemon.c`: lifecycle. Initializes tables/log/listener, runs accept loop,
  spawns per-client worker threads, starts the connection watcher, installs
  signal handlers (SIGINT/SIGTERM/SIGHUP/SIGCHLD on POSIX, console handler on
  Windows), removes the socket/pidfile on shutdown and accepts a
  self-connect wake-up during shutdown.
- `handlers.c`: dispatch for all commands (status, policy, events, conns,
  drop, launch, hooks, install/uninstall, check-exec, protect, reload,
  shutdown). Hook events delivered by preloaded processes are ingested here
  and counted in statistics.
- `connwatch.c`: periodic scan; applies policy to new/unknown connections,
  flags or drops violations under enforce/auto_drop with optional grace time.
- `launch_posix.c` / `launch_win32.c`: supervised program start with hook
  preload (sets `LD_PRELOAD` and `TWIDS_SOCKET`) or DLL injection.
- `daemonize.c` (POSIX) / `service_win32.c` (SCM service control).
- `daemon_int.h`: internal daemon state shared by the modules.

### Hook libraries (`src/twidshook`)

- `hook_posix.c`: wrappers for `execve`, `execv`, `execvp`, `execvpe`,
  `execl`, `execlp`, `fork`, `posix_spawn`, `posix_spawnp`, `system`, `popen`,
  `XOpenDisplay`, `XCloseDisplay`, `wl_display_connect`,
  `wl_display_disconnect`. On load it resolves originals and installs GOT
  hooks; wrappers ask the daemon's `check-exec` command (or evaluate deny
  requests through daemon policy) and emit events over the IPC socket.
- `hook_win32.c`: wrappers for `CreateProcessA/W`, `WinExec`,
  `ShellExecuteA/W`, `system` (see source for exact export/wrapper table),
  DllMain installs IAT hooks and reports to the named pipe.

### Client (`src/twidsctl` and `client.c`)

`twids_client_open()` performs the HELLO/WELCOME handshake with metadata
(pid/uid/name/comm/version). `twids_client_simple()` sends a tokenized request
and returns a response frame. `twidsctl` maps commands to requests, formats
human output and maps daemon status codes to exit status (0 OK, 2 for denied /
bad request, 3 not found, 1 error). `watch` polls `events-since`.
