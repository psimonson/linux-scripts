# TWIDS IPC protocol

All integers in the frame header are network byte order. Every message is a
16-byte header followed by `length` payload bytes (max 1 MiB).

| Offset | Size | Field |
| --- | --- | --- |
| 0 | 4 | magic `TWID` (0x54 0x57 0x49 0x44) |
| 4 | 1 | protocol version (1) |
| 5 | 1 | frame type |
| 6 | 2 | flags/status |
| 8 | 4 | sequence number (currently 0/echo) |
| 12 | 4 | payload length |

Frame types:

- `1 HELLO` (client → daemon), `2 WELCOME` (daemon → client)
- `3 REQUEST`, `4 RESPONSE`
- `5 EVENT` (reserved for pushed events; current clients poll events instead)
- `6 BYE`

`flags` on a `RESPONSE` carries the status code:

| Code | Name | Meaning |
| --- | --- | --- |
| 0 | `TWIDS_OK` | success |
| 1 | `TWIDS_ERR` | general error, payload contains description |
| 2 | `TWIDS_DENIED` | policy denied action (e.g. `check-exec`) |
| 3 | `TWIDS_BADREQ` | malformed/unknown request |
| 4 | `TWIDS_NOTFOUND` | referenced item not found |

## Handshake

After connecting, the client sends a `HELLO` with NUL-separated tokens:
`pid`, `uid`, `name`, `comm`, `version` as `key=value` records joined by NUL.
The daemon replies with a `WELCOME` response frame. Clients then send
`REQUEST` frames: payload is NUL-separated argv tokens (command first, then
arguments). Responses are UTF-8/ASCII text, either free text or one
`key=value` record per line depending on the command (see `handlers.c` and
`twidsctl/output.c`). `twidsctl` sends a `BYE` before closing.

## Event format

Events returned by `events` / `events-since` are newline-separated lines of the
form:

```
seq=<n> time=<unix-sec> type=<type> pid=<pid> ppid=<ppid> uid=<uid> comm=<comm> <detail key=value...>
```

`detail` contains command/event-specific escaped `key=value` fields, for
example `path=/bin/false argv0=/bin/false verdict=denied reason=...`, or
`kind=fork`, `kind=atexit`, `conn=<id> local=... remote=... verdict=dropped`.
Values are escaped so an event is always a single line. `comm` is truncated to
`TWIDS_COMM_MAX` (32 bytes). `events-since <seq>` returns events with a larger
sequence number and excludes the `next=<seq>` cursor line.

## Endpoints

- Unix/Android: AF_UNIX stream socket (default `/run/twids/twidsd.sock`,
  Android `/data/local/tmp/twidsd.sock`).
- Windows: named pipe `\\.\pipe\twidsd`, byte mode, duplex; ACL grants SYSTEM,
  Administrators and the owning user.

`TWIDS_SOCKET` overrides the socket used by hook libraries and clients when
no explicit path is given.
