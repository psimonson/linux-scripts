# Windows

## Building

The Windows sources are selected by `TWIDS_OS_WINDOWS` in `platform.h` and by
the `TWIDS_WINDOWS` automake conditional:

- `src/libtwids/platform_win32.c`, `ipc_win32.c`, `conns_win32.c`,
  `got_iat.c`
- `src/twidsd/launch_win32.c`, `service_win32.c`
- `src/twidshook/hook_win32.c`

With a MinGW-w64 cross toolchain:

```sh
scripts/build-windows.sh x86_64-w64-mingw32
```

This configures an out-of-tree build under `build-windows-<host>` and links
against `ws2_32`, `iphlpapi`, `psapi`, `advapi32`, `shell32` and `user32`.
On MSYS2/MinGW, an in-tree `./configure --host=... && make` works as well.
Native MSVC builds are not provided with project files; the C sources are
C89 and could be compiled with cl.exe after supplying `config.h` equivalents,
but that path is untested.

## Runtime model

- IPC: named pipe `\\.\pipe\twidsd` (byte mode, duplex, max 64 KiB buffers,
  unlimited instances). The security descriptor allows SYSTEM,
  Administrators and the owning user full access.
- Connection table: `GetExtendedTcpTable` (TCP owner PID and state; UDP
  tables are not tracked by the current watcher) and `SetTcpEntry` for
  tearing down denied connections.
- Hook engine: walks import descriptors of loaded modules (skipping the hook
  DLL itself), overwrites matching IAT slots after `VirtualProtect`, and
  resolves originals with `GetProcAddress`. The original import table is
  consulted to find names. Uninstall restores saved slots.
- Hook DLL name: `libtwidshook.dll` (configured path defaults to
  `<libdir>/twids/libtwidshook.dll`).

## Service and deployment

`twidsd` includes SCM hooks:

- `twidsd --install-service` registers the service (requires administrator).
- `twidsd --service` is the service entry point used by the SCM; it runs the
  daemon and handles stop/shutdown control events.
- `twidsd --remove-service` removes it.

Hooks can be deployed with `twidsctl launch <program> [args...]` (creates the
process suspended and injects `libtwidshook.dll` with a remote thread calling
`LoadLibraryA`), or `twidsctl install-hooks` to set `AppInit_DLLs` and
`LoadAppInit_DLLs` under `HKLM\...\Windows NT\CurrentVersion\Windows`
(requires administrator; affects processes loading user32). `twidsctl protect
<pid>` injects the hook DLL into a running process with the same remote-thread
technique (requires administrator and matching architecture).

Warning: `AppInit_DLLs` is a global injection mechanism and is disabled or
restricted on modern hardened Windows configurations. Prefer per-process
`launch` or an external EDR/allow-listing mechanism where possible. The
Windows code paths require compilation on a Windows/mingw host; verify them
before deployment.
