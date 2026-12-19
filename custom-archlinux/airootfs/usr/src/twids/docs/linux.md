# Linux / Unix usage

## Build and test

```sh
autoreconf -fi
./configure --enable-werror --prefix=/usr/local
make -j4
make check
sudo make install
```

The configure step records the install prefix, default config path, socket
path and hook library path as C strings. Use `--with-socket-path`, or
`--with-config-path` to change the defaults. At runtime `twidsd` accepts:

- `-f`/`--foreground`, `-c`/`--config FILE`, `-s`/`--socket PATH`,
  `-l`/`--logfile FILE` (use `-` or `stderr` for stderr), `-d`/`--debug`
- `--check-config`, `--self-test`, `--version`, `--help`

Without `-f`, the daemon forks into the background (via `daemonize.c`). If no
logfile is configured it logs to `/tmp/twidsd-<uid>.log`.

## Daemon operation

1. Loads the config file (or defaults, if missing and not explicitly given).
2. Validates policy and builds rule tables; `--check-config` stops here.
3. Opens the IPC socket, writes the pidfile, starts the connection watcher
   thread if `watch_conns=1`, and serves clients.
4. Each client gets a worker thread (capped at 32). Hook event messages
   update daemon statistics and the event log.
5. SIGTERM/SIGINT request shutdown; SIGHUP triggers a config reload; SIGPIPE
   is ignored; SIGCHLD is ignored so launched children are reaped by init or
   waited by their parent as needed.

## Connection dropping

`conns_linux.c` parses `/proc/net/tcp` and `/proc/net/tcp6`, decodes IPv4/IPv6
addresses and TCP states, and maps socket inodes to PIDs by reading
`/proc/<pid>/fd` links (only processes visible to the daemon user). If the
kernel headers and `SOCK_DESTROY` netlink request are available, denied
connections are torn down with an `INET_DIAG` destroy request. That request
needs `CAP_NET_ADMIN` (normally root); otherwise the failure is logged and
the connection remains in the table.

## System-wide hook deployment

`twidsctl install-hooks` requires root and appends the configured hook library
to `/etc/ld.so.preload`; `uninstall-hooks` removes it. This affects every
dynamically linked program started afterwards. For safer scoped testing use
`twidsctl launch <program> [args...]`, which preloads the library for that
child and passes `TWIDS_SOCKET`.

The ELF engine patches PLT/GOT entries using `dl_iterate_phdr` and relocation
tables, resolving originals with `dlsym(RTLD_NEXT)`. Optional symbols (X11,
Wayland) are skipped when absent from the target process. Wrappers report
events and query exec policy at call time; denial returns an error to the
caller (`EACCES` for exec, `EPERM` for fork/spawn, as implemented in
`hook_posix.c`). Note that the shell may report a denied command as exit
status 126/`Permission denied` when the wrapper refuses `execve`.
