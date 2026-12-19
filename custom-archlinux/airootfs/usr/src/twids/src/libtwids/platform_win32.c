/*
 * TWIDS - Windows platform layer.
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#include "twids/platform.h"

#ifdef TWIDS_OS_WINDOWS

#include <ctype.h>
#include <psapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

int twids_net_init(void)
{
    WSADATA wsa;
    return WSAStartup(MAKEWORD(2, 2), &wsa) == 0 ? 0 : -1;
}

void twids_net_cleanup(void)
{
    WSACleanup();
}

int twids_sock_close(twids_socket_t s)
{
    if (s == INVALID_SOCKET) {
        return 0;
    }
    return closesocket(s) == 0 ? 0 : -1;
}

int twids_sock_errno(void)
{
    return (int)WSAGetLastError();
}

void twids_sock_strerror(int err, char *buf, size_t buflen)
{
    DWORD n;
    n = FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM |
                       FORMAT_MESSAGE_IGNORE_INSERTS,
                       NULL, (DWORD)err, 0, buf, (DWORD)buflen, NULL);
    if (n == 0) {
        twids_snprintf(buf, buflen, "socket error %d", err);
    } else {
        while (n > 0 && (buf[n - 1] == '\r' || buf[n - 1] == '\n' ||
                         buf[n - 1] == ' ')) {
            buf[--n] = '\0';
        }
    }
}

int twids_sock_set_nonblock(twids_socket_t s, int on)
{
    u_long mode = on ? 1UL : 0UL;
    return ioctlsocket(s, FIONBIO, &mode) == 0 ? 0 : -1;
}

int twids_sock_set_cloexec(twids_socket_t s)
{
    return SetHandleInformation((HANDLE)s, HANDLE_FLAG_INHERIT, 0) ? 0 : -1;
}

int twids_sock_send(twids_socket_t s, const void *buf, size_t len)
{
    int n = send(s, (const char *)buf,
                 (int)(len > 0x7fffffffU ? 0x7fffffffU : len), 0);
    return n;
}

int twids_sock_recv(twids_socket_t s, void *buf, size_t len)
{
    return recv(s, (char *)buf,
                (int)(len > 0x7fffffffU ? 0x7fffffffU : len), 0);
}

int twids_sock_wait(twids_socket_t s, int for_write, int timeout_ms)
{
    fd_set set;
    struct timeval tv;
    int rc;

    FD_ZERO(&set);
    FD_SET(s, &set);
    tv.tv_sec = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;
    rc = select(0, for_write ? NULL : &set, for_write ? &set : NULL,
                NULL, timeout_ms < 0 ? NULL : &tv);
    if (rc == 0) {
        return 0;
    }
    return rc > 0 ? 1 : -1;
}

long twids_sock_peer_uid(twids_socket_t s)
{
    (void)s;
    return -1;
}

long twids_getpid(void)
{
    return (long)GetCurrentProcessId();
}

long twids_getppid(void)
{
    return 0;
}

long twids_getuid(void)
{
    return 0;
}

int twids_get_comm(long pid, char *out, size_t outlen)
{
    HANDLE proc;
    char path[MAX_PATH];
    DWORD len = (DWORD)sizeof(path);
    char *base;

    if (outlen == 0) {
        return -1;
    }
    out[0] = '\0';
    proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, (DWORD)pid);
    if (proc != NULL) {
        if (QueryFullProcessImageNameA(proc, 0, path, &len)) {
            base = strrchr(path, '\\');
            if (base == NULL) {
                base = strrchr(path, '/');
            }
            twids_strlcpy(out, base != NULL ? base + 1 : path, outlen);
            CloseHandle(proc);
            return 0;
        }
        CloseHandle(proc);
    }
    twids_strlcpy(out, "?", outlen);
    return -1;
}

int twids_is_admin(void)
{
    HANDLE token;
    TOKEN_ELEVATION elev;
    DWORD needed = 0;
    int admin = 0;

    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        if (GetTokenInformation(token, TokenElevation, &elev, sizeof(elev),
                                &needed)) {
            admin = elev.TokenIsElevated ? 1 : 0;
        }
        CloseHandle(token);
    }
    return admin;
}

unsigned long twids_now_ms(void)
{
    return (unsigned long)GetTickCount64();
}

unsigned long twids_now_sec(void)
{
    return (unsigned long)time(NULL);
}

void twids_sleep_ms(unsigned long ms)
{
    Sleep((DWORD)ms);
}

int twids_mutex_init(twids_mutex_t *m)
{
    InitializeCriticalSection(m);
    return 0;
}

void twids_mutex_destroy(twids_mutex_t *m)
{
    DeleteCriticalSection(m);
}

void twids_mutex_lock(twids_mutex_t *m)
{
    EnterCriticalSection(m);
}

void twids_mutex_unlock(twids_mutex_t *m)
{
    LeaveCriticalSection(m);
}

struct twids_thread_start {
    void *(*fn)(void *);
    void *arg;
};

static DWORD WINAPI twids_thread_entry(LPVOID p)
{
    struct twids_thread_start *st = (struct twids_thread_start *)p;
    void *(*fn)(void *) = st->fn;
    void *arg = st->arg;
    free(st);
    fn(arg);
    return 0;
}

int twids_thread_create(twids_thread_t *t, void *(*fn)(void *), void *arg)
{
    struct twids_thread_start *st;

    st = (struct twids_thread_start *)malloc(sizeof(*st));
    if (st == NULL) {
        return -1;
    }
    st->fn = fn;
    st->arg = arg;
    *t = CreateThread(NULL, 0, twids_thread_entry, st, 0, NULL);
    if (*t == NULL) {
        free(st);
        return -1;
    }
    return 0;
}

int twids_thread_join(twids_thread_t t)
{
    DWORD rc = WaitForSingleObject(t, INFINITE);
    CloseHandle(t);
    return rc == WAIT_OBJECT_0 ? 0 : -1;
}

int twids_thread_detach(twids_thread_t t)
{
    return CloseHandle(t) ? 0 : -1;
}

void twids_thread_exit(void)
{
    ExitThread(0);
}

int twids_vsnprintf(char *buf, size_t len, const char *fmt, va_list ap)
{
    int n;

    if (len == 0) {
        return 0;
    }
    n = _vsnprintf(buf, len, fmt, ap);
    buf[len - 1] = '\0';
    return n;
}

int twids_snprintf(char *buf, size_t len, const char *fmt, ...)
{
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = twids_vsnprintf(buf, len, fmt, ap);
    va_end(ap);
    return n;
}

twids_u32 twids_random_u32(void)
{
    static int seeded = 0;
    if (!seeded) {
        srand((unsigned int)(time(NULL) ^ GetCurrentProcessId() ^
                             GetTickCount()));
        seeded = 1;
    }
    return ((twids_u32)rand() << 16) ^ (twids_u32)rand();
}

/* ---------------------------------------------------------------------- */
/* Hook deployment: AppInit_DLLs                                          */
/* ---------------------------------------------------------------------- */

#define TWIDS_APPINIT_KEY \
    "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Windows"

static int appinit_read(char *buf, DWORD buflen)
{
    HKEY key;
    DWORD type = 0;
    DWORD len = buflen;

    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, TWIDS_APPINIT_KEY, 0,
                      KEY_READ | KEY_WOW64_64KEY, &key) != ERROR_SUCCESS) {
        return -1;
    }
    if (RegQueryValueExA(key, "AppInit_DLLs", NULL, &type,
                         (LPBYTE)buf, &len) != ERROR_SUCCESS) {
        buf[0] = '\0';
        RegCloseKey(key);
        return 1;
    }
    buf[buflen - 1] = '\0';
    RegCloseKey(key);
    return 0;
}

int twids_platform_install_hooks(const char *hook_path, char *err, size_t errlen)
{
    HKEY key;
    char current[2048];
    char updated[2048];
    DWORD one = 1;
    LONG rc;

    if (!twids_is_admin()) {
        twids_strlcpy(err, "administrator privileges required", errlen);
        return -1;
    }
    if (appinit_read(current, sizeof(current)) < 0) {
        twids_strlcpy(err, "cannot read AppInit_DLLs", errlen);
        return -1;
    }
    if (strstr(current, hook_path) != NULL) {
        twids_strlcpy(err, "hook library is already installed", errlen);
        return 0;
    }
    if (current[0] != '\0' && current[strlen(current) - 1] != ' ') {
        twids_snprintf(updated, sizeof(updated), "%s %s", current, hook_path);
    } else {
        twids_snprintf(updated, sizeof(updated), "%s%s", current, hook_path);
    }
    rc = RegOpenKeyExA(HKEY_LOCAL_MACHINE, TWIDS_APPINIT_KEY, 0,
                       KEY_SET_VALUE | KEY_WOW64_64KEY, &key);
    if (rc != ERROR_SUCCESS) {
        twids_strlcpy(err, "cannot open AppInit_DLLs key", errlen);
        return -1;
    }
    rc = RegSetValueExA(key, "AppInit_DLLs", 0, REG_SZ,
                        (const BYTE *)updated, (DWORD)strlen(updated) + 1);
    if (rc == ERROR_SUCCESS) {
        RegSetValueExA(key, "LoadAppInit_DLLs", 0, REG_DWORD,
                       (const BYTE *)&one, sizeof(one));
    }
    RegCloseKey(key);
    if (rc != ERROR_SUCCESS) {
        twids_strlcpy(err, "cannot write AppInit_DLLs", errlen);
        return -1;
    }
    return 0;
}

int twids_platform_uninstall_hooks(const char *hook_path, char *err, size_t errlen)
{
    HKEY key;
    char current[2048];
    char updated[2048];
    char *p;
    size_t hlen;

    if (!twids_is_admin()) {
        twids_strlcpy(err, "administrator privileges required", errlen);
        return -1;
    }
    if (appinit_read(current, sizeof(current)) < 0) {
        twids_strlcpy(err, "cannot read AppInit_DLLs", errlen);
        return -1;
    }
    p = strstr(current, hook_path);
    if (p == NULL) {
        twids_strlcpy(err, "hook library is not installed", errlen);
        return 0;
    }
    hlen = strlen(hook_path);
    memmove(p, p + hlen, strlen(p + hlen) + 1);
    if (p > current && p[-1] == ' ') {
        memmove(p - 1, p, strlen(p) + 1);
    }
    while (*current == ' ') {
        memmove(current, current + 1, strlen(current));
    }
    twids_strlcpy(updated, current, sizeof(updated));
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, TWIDS_APPINIT_KEY, 0,
                      KEY_SET_VALUE | KEY_WOW64_64KEY, &key) != ERROR_SUCCESS) {
        twids_strlcpy(err, "cannot open AppInit_DLLs key", errlen);
        return -1;
    }
    RegSetValueExA(key, "AppInit_DLLs", 0, REG_SZ,
                   (const BYTE *)updated, (DWORD)strlen(updated) + 1);
    RegCloseKey(key);
    return 0;
}

int twids_platform_hooks_installed(const char *hook_path)
{
    char current[2048];
    if (appinit_read(current, sizeof(current)) < 0) {
        return 0;
    }
    return strstr(current, hook_path) != NULL;
}

int twids_platform_inject(const char *hook_path, long pid,
                          char *err, size_t errlen)
{
    HANDLE proc;
    HANDLE thread;
    void *remote;
    SIZE_T wrote = 0;
    size_t len;
    FARPROC loadlib;
    DWORD code = 0;
    HMODULE k32;

    proc = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_VM_OPERATION |
                       PROCESS_VM_WRITE | PROCESS_QUERY_INFORMATION,
                       FALSE, (DWORD)pid);
    if (proc == NULL) {
        twids_strlcpy(err, "OpenProcess failed (need administrator)", errlen);
        return -1;
    }
    len = strlen(hook_path) + 1;
    remote = VirtualAllocEx(proc, NULL, len, MEM_COMMIT | MEM_RESERVE,
                            PAGE_READWRITE);
    if (remote == NULL) {
        CloseHandle(proc);
        twids_strlcpy(err, "VirtualAllocEx failed", errlen);
        return -1;
    }
    if (!WriteProcessMemory(proc, remote, hook_path, len, &wrote) ||
        wrote != len) {
        VirtualFreeEx(proc, remote, 0, MEM_RELEASE);
        CloseHandle(proc);
        twids_strlcpy(err, "WriteProcessMemory failed", errlen);
        return -1;
    }
    k32 = GetModuleHandleA("kernel32.dll");
    loadlib = GetProcAddress(k32, "LoadLibraryA");
    thread = CreateRemoteThread(proc, NULL, 0,
                                (LPTHREAD_START_ROUTINE)loadlib,
                                remote, 0, NULL);
    if (thread == NULL) {
        VirtualFreeEx(proc, remote, 0, MEM_RELEASE);
        CloseHandle(proc);
        twids_strlcpy(err, "CreateRemoteThread failed", errlen);
        return -1;
    }
    WaitForSingleObject(thread, 10000);
    GetExitCodeThread(thread, &code);
    CloseHandle(thread);
    VirtualFreeEx(proc, remote, 0, MEM_RELEASE);
    CloseHandle(proc);
    if (code == 0) {
        twids_strlcpy(err, "LoadLibrary in target failed", errlen);
        return -1;
    }
    return 0;
}

#endif /* TWIDS_OS_WINDOWS */
