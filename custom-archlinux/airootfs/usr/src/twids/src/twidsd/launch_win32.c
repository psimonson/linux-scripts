/*
 * TWIDS - Windows supervised launch (CreateProcess + IAT hook DLL injection).
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#include "daemon_int.h"

#ifdef TWIDS_OS_WINDOWS

#include <stdlib.h>
#include <string.h>

static void append_arg(struct twids_buf *b, const char *arg)
{
    const char *p;
    int need_quote = (*arg == '\0');
    for (p = arg; *p != '\0'; p++) {
        if (*p == ' ' || *p == '\t' || *p == '"') {
            need_quote = 1;
            break;
        }
    }
    if (b->len > 0) {
        twids_buf_append(b, " ");
    }
    if (!need_quote) {
        twids_buf_append(b, arg);
        return;
    }
    twids_buf_append(b, "\"");
    for (p = arg; *p != '\0'; p++) {
        if (*p == '"') {
            twids_buf_append(b, "\\\"");
        } else {
            char c[2];
            c[0] = *p;
            c[1] = '\0';
            twids_buf_append(b, c);
        }
    }
    twids_buf_append(b, "\"");
}

static int inject_dll(HANDLE proc, const char *dll, char *err, size_t errlen)
{
    size_t len = strlen(dll) + 1;
    void *remote;
    SIZE_T wrote = 0;
    FARPROC loadlib;
    HANDLE th;
    DWORD code = 0;

    remote = VirtualAllocEx(proc, NULL, len, MEM_COMMIT | MEM_RESERVE,
                            PAGE_READWRITE);
    if (remote == NULL) {
        twids_strlcpy(err, "VirtualAllocEx failed", errlen);
        return -1;
    }
    if (!WriteProcessMemory(proc, remote, dll, len, &wrote) || wrote != len) {
        VirtualFreeEx(proc, remote, 0, MEM_RELEASE);
        twids_strlcpy(err, "WriteProcessMemory failed", errlen);
        return -1;
    }
    loadlib = GetProcAddress(GetModuleHandleA("kernel32.dll"), "LoadLibraryA");
    th = CreateRemoteThread(proc, NULL, 0, (LPTHREAD_START_ROUTINE)loadlib,
                            remote, 0, NULL);
    if (th == NULL) {
        VirtualFreeEx(proc, remote, 0, MEM_RELEASE);
        twids_strlcpy(err, "CreateRemoteThread failed", errlen);
        return -1;
    }
    WaitForSingleObject(th, 10000);
    GetExitCodeThread(th, &code);
    CloseHandle(th);
    VirtualFreeEx(proc, remote, 0, MEM_RELEASE);
    if (code == 0) {
        twids_strlcpy(err, "hook DLL LoadLibrary failed in child", errlen);
        return -1;
    }
    return 0;
}

int twidsd_launch(struct twids_daemon *d, int argc, char **argv,
                  struct twids_buf *out, char *err, size_t errlen)
{
    struct twids_buf cmd;
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    int i;
    DWORD attrs;

    if (argc < 2 || argv[1][0] == '\0') {
        twids_snprintf(err, errlen, "usage: launch <program> [args...]");
        return -1;
    }
    twids_buf_init(&cmd);
    for (i = 1; i < argc; i++) {
        append_arg(&cmd, argv[i]);
    }
    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    memset(&pi, 0, sizeof(pi));
    if (!CreateProcessA(NULL, cmd.data, NULL, NULL, FALSE,
                        CREATE_SUSPENDED, NULL, NULL, &si, &pi)) {
        twids_snprintf(err, errlen, "CreateProcess failed: %lu",
                       (unsigned long)GetLastError());
        twids_buf_free(&cmd);
        return -1;
    }
    attrs = GetFileAttributesA(d->cfg.hook_library);
    if (attrs != INVALID_FILE_ATTRIBUTES) {
        if (inject_dll(pi.hProcess, d->cfg.hook_library, err, errlen) != 0) {
            TerminateProcess(pi.hProcess, 1);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            twids_buf_free(&cmd);
            return -1;
        }
    }
    ResumeThread(pi.hThread);
    twids_buf_appendf(out, "pid=%lu\n", (unsigned long)pi.dwProcessId);
    twids_eventlog_add(&d->events, TWIDS_EV_DAEMON, twids_getpid(), 0,
                       twids_getuid(), "twidsd", "event=launch pid=%lu path=%s",
                       (unsigned long)pi.dwProcessId, argv[1]);
    twids_log(TWIDS_LOG_INFO, "launched pid %lu: %s",
              (unsigned long)pi.dwProcessId, argv[1]);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    twids_buf_free(&cmd);
    return 0;
}

#endif /* TWIDS_OS_WINDOWS */
