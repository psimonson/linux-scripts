/*
 * TWIDS - Windows named pipe transport.
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#include "twids/ipc.h"

#ifdef TWIDS_OS_WINDOWS

#include <sddl.h>
#include <stdlib.h>
#include <string.h>

struct twids_conn {
    HANDLE h;
};

struct twids_listener {
    HANDLE h;
    char path[TWIDS_PATH_MAX];
};

static HANDLE create_pipe(const char *path)
{
    SECURITY_ATTRIBUTES sa;
    SECURITY_DESCRIPTOR *sd = NULL;
    HANDLE h;
    DWORD open_mode;

    memset(&sa, 0, sizeof(sa));
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = FALSE;
    /*
     * SYSTEM and Administrators get full access; the owner of the pipe
     * (the user running twidsd) also gets full access so an unprivileged
     * per-user daemon remains usable.  Everyone else is denied.
     */
    if (ConvertStringSecurityDescriptorToSecurityDescriptorA(
            "D:P(A;;GA;;;SY)(A;;GA;;;BA)(A;;GA;;;OW)",
            SDDL_REVISION_1, &sd, NULL)) {
        sa.lpSecurityDescriptor = sd;
    }
    open_mode = PIPE_ACCESS_DUPLEX;
    h = CreateNamedPipeA(path, open_mode,
                         PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT,
                         PIPE_UNLIMITED_INSTANCES,
                         65536, 65536, 0, &sa);
    if (sd != NULL) {
        LocalFree(sd);
    }
    return h;
}

twids_listener_t *twids_listener_open(const char *path, char *err, size_t errlen)
{
    twids_listener_t *l;
    HANDLE h;

    h = create_pipe(path);
    if (h == INVALID_HANDLE_VALUE) {
        twids_snprintf(err, errlen, "CreateNamedPipe failed: %lu",
                       (unsigned long)GetLastError());
        return NULL;
    }
    l = (twids_listener_t *)malloc(sizeof(*l));
    if (l == NULL) {
        CloseHandle(h);
        twids_strlcpy(err, "out of memory", errlen);
        return NULL;
    }
    l->h = h;
    twids_strlcpy(l->path, path, sizeof(l->path));
    return l;
}

twids_conn_t *twids_listener_accept(twids_listener_t *l, int timeout_ms)
{
    twids_conn_t *c;
    HANDLE next;

    (void)timeout_ms;
    if (l == NULL || l->h == INVALID_HANDLE_VALUE) {
        return NULL;
    }
    if (!ConnectNamedPipe(l->h, NULL)) {
        DWORD e = GetLastError();
        if (e != ERROR_PIPE_CONNECTED) {
            return NULL;
        }
    }
    next = create_pipe(l->path);
    c = (twids_conn_t *)malloc(sizeof(*c));
    if (c == NULL) {
        DisconnectNamedPipe(l->h);
        CloseHandle(l->h);
        l->h = next;
        return NULL;
    }
    c->h = l->h;
    l->h = next;
    return c;
}

void twids_listener_close(twids_listener_t *l)
{
    if (l == NULL) {
        return;
    }
    if (l->h != INVALID_HANDLE_VALUE) {
        CloseHandle(l->h);
    }
    free(l);
}

const char *twids_listener_path(const twids_listener_t *l)
{
    return l != NULL ? l->path : "";
}

twids_conn_t *twids_conn_connect(const char *path, int timeout_ms,
                                 char *err, size_t errlen)
{
    HANDLE h;
    twids_conn_t *c;
    DWORD mode = PIPE_READMODE_BYTE;
    unsigned long waited = 0;

    for (;;) {
        h = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, NULL,
                        OPEN_EXISTING, 0, NULL);
        if (h != INVALID_HANDLE_VALUE) {
            break;
        }
        if (GetLastError() != ERROR_PIPE_BUSY) {
            twids_snprintf(err, errlen, "cannot open %s: %lu", path,
                           (unsigned long)GetLastError());
            return NULL;
        }
        if (waited >= (unsigned long)(timeout_ms > 0 ? timeout_ms : 1000)) {
            twids_strlcpy(err, "pipe busy", errlen);
            return NULL;
        }
        if (!WaitNamedPipeA(path, 50)) {
            waited += 50;
        } else {
            waited += 50;
        }
    }
    SetNamedPipeHandleState(h, &mode, NULL, NULL);
    c = (twids_conn_t *)malloc(sizeof(*c));
    if (c == NULL) {
        CloseHandle(h);
        twids_strlcpy(err, "out of memory", errlen);
        return NULL;
    }
    c->h = h;
    return c;
}

void twids_conn_close(twids_conn_t *c)
{
    if (c == NULL) {
        return;
    }
    FlushFileBuffers(c->h);
    DisconnectNamedPipe(c->h);
    CloseHandle(c->h);
    free(c);
}

int twids_conn_valid(const twids_conn_t *c)
{
    return c != NULL && c->h != INVALID_HANDLE_VALUE;
}

int twids_conn_read(twids_conn_t *c, void *buf, size_t len, int timeout_ms)
{
    DWORD avail = 0;
    DWORD got = 0;
    unsigned long deadline;

    if (c == NULL || len == 0) {
        return -1;
    }
    deadline = twids_now_ms() + (unsigned long)(timeout_ms > 0 ? timeout_ms : 0);
    for (;;) {
        if (!PeekNamedPipe(c->h, NULL, 0, NULL, &avail, NULL)) {
            return -1;
        }
        if (avail > 0) {
            if (!ReadFile(c->h, buf, (DWORD)(len > 0x7fffffffU ? 0x7fffffffU : len),
                          &got, NULL)) {
                return -1;
            }
            return (int)got;
        }
        if (timeout_ms == 0) {
            return 0;
        }
        if (timeout_ms > 0 && twids_now_ms() >= deadline) {
            return 0;
        }
        twids_sleep_ms(5);
    }
}

int twids_conn_write(twids_conn_t *c, const void *buf, size_t len,
                     int timeout_ms)
{
    DWORD written = 0;

    (void)timeout_ms;
    if (c == NULL || len == 0) {
        return -1;
    }
    if (!WriteFile(c->h, buf,
                   (DWORD)(len > 0x7fffffffU ? 0x7fffffffU : len),
                   &written, NULL)) {
        return -1;
    }
    return (int)written;
}

long twids_conn_peer_uid(twids_conn_t *c)
{
    ULONG pid = 0;
    HANDLE proc;
    HANDLE token = NULL;
    BYTE buf[256];
    DWORD needed = 0;
    TOKEN_USER *tu;
    TOKEN_ELEVATION elev;
    HANDLE self;
    HANDLE self_token = NULL;
    BYTE sbuf[256];
    DWORD sneeded = 0;
    TOKEN_USER *stu;
    long result = -1;

    if (c == NULL || !GetNamedPipeClientProcessId(c->h, &pid)) {
        return -1;
    }
    proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (proc == NULL) {
        return -1;
    }
    if (OpenProcessToken(proc, TOKEN_QUERY, &token)) {
        if (GetTokenInformation(token, TokenUser, buf, sizeof(buf), &needed)) {
            tu = (TOKEN_USER *)buf;
            self = GetCurrentProcess();
            if (OpenProcessToken(self, TOKEN_QUERY, &self_token)) {
                if (GetTokenInformation(self_token, TokenUser, sbuf,
                                        sizeof(sbuf), &sneeded)) {
                    stu = (TOKEN_USER *)sbuf;
                    if (EqualSid(tu->User.Sid, stu->User.Sid)) {
                        result = 0;
                    }
                }
                CloseHandle(self_token);
            }
            if (result != 0 &&
                GetTokenInformation(token, TokenElevation, &elev,
                                    sizeof(elev), &needed) &&
                elev.TokenIsElevated) {
                result = 0;
            }
        }
        CloseHandle(token);
    }
    CloseHandle(proc);
    return result;
}

#endif /* TWIDS_OS_WINDOWS */
