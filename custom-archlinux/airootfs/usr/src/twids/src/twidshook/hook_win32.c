/*
 * TWIDS - Windows IAT hook DLL.
 *
 * Patches the Import Address Table of every loaded module so that process
 * creation, shell execution and GUI launches are routed through TWIDS and
 * checked against twidsd policy.
 *
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#include "twids.h"

#ifdef TWIDS_OS_WINDOWS

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HOOK_TIMEOUT_MS 300

static char g_sock_path[TWIDS_PATH_MAX];
static twids_client_t g_client;
static twids_mutex_t g_hook_lock;
static int g_lock_ready = 0;
static unsigned long g_next_retry_ms = 0;
static int g_debug = 0;

static BOOL WINAPI wrap_CreateProcessA(
    LPCSTR app, LPSTR cmd, LPSECURITY_ATTRIBUTES pa, LPSECURITY_ATTRIBUTES ta,
    BOOL inherit, DWORD flags, LPVOID env, LPCSTR cwd,
    LPSTARTUPINFOA si, LPPROCESS_INFORMATION pi);
static BOOL WINAPI wrap_CreateProcessW(
    LPCWSTR app, LPWSTR cmd, LPSECURITY_ATTRIBUTES pa, LPSECURITY_ATTRIBUTES ta,
    BOOL inherit, DWORD flags, LPVOID env, LPCWSTR cwd,
    LPSTARTUPINFOW si, LPPROCESS_INFORMATION pi);
static UINT WINAPI wrap_WinExec(LPCSTR cmd, UINT show);
static HINSTANCE WINAPI wrap_ShellExecuteA(HWND hwnd, LPCSTR op, LPCSTR file,
                                           LPCSTR params, LPCSTR dir,
                                           INT show);
static HINSTANCE WINAPI wrap_ShellExecuteW(HWND hwnd, LPCWSTR op,
                                           LPCWSTR file, LPCWSTR params,
                                           LPCWSTR dir, INT show);
static int wrap_system(const char *cmd);

static void *to_ptr(void (*f)(void))
{
    union {
        void (*f)(void);
        void *p;
    } u;
    u.f = f;
    return u.p;
}

#define FP(x) to_ptr((void (*)(void))(x))

static struct twids_hook_target g_targets[] = {
    { "CreateProcessA", NULL, NULL, 0 },
    { "CreateProcessW", NULL, NULL, 0 },
    { "WinExec", NULL, NULL, 0 },
    { "ShellExecuteA", NULL, NULL, 0 },
    { "ShellExecuteW", NULL, NULL, 0 },
    { "system", NULL, NULL, 0 },
};

static void init_targets(void)
{
    g_targets[0].replacement = FP(wrap_CreateProcessA);
    g_targets[1].replacement = FP(wrap_CreateProcessW);
    g_targets[2].replacement = FP(wrap_WinExec);
    g_targets[3].replacement = FP(wrap_ShellExecuteA);
    g_targets[4].replacement = FP(wrap_ShellExecuteW);
    g_targets[5].replacement = FP(wrap_system);
}

#define N_TARGETS ((int)(sizeof(g_targets) / sizeof(g_targets[0])))

static void *twids_orig(const char *name)
{
    int i;
    for (i = 0; i < N_TARGETS; i++) {
        if (strcmp(g_targets[i].name, name) == 0) {
            return g_targets[i].original;
        }
    }
    return NULL;
}

#define ORIG_INT(ret, failval, name, params, args) \
    do { \
        union { void *p; ret (WINAPI *f) params; } u_; \
        u_.p = twids_orig(name); \
        if (u_.f == NULL) { \
            SetLastError(ERROR_PROC_NOT_FOUND); \
            return failval; \
        } \
        return u_.f args; \
    } while (0)

static void hook_dbg(const char *fmt, ...)
{
    va_list ap;
    if (!g_debug) {
        return;
    }
    va_start(ap, fmt);
    fprintf(stderr, "twidshook: ");
    vfprintf(stderr, fmt, ap);
    fprintf(stderr, "\n");
    va_end(ap);
}

static void hook_close_client(void)
{
    if (g_client.conn != NULL) {
        twids_client_close(&g_client);
    }
    g_client.conn = NULL;
}

static int ensure_client_locked(void)
{
    char err[192];

    if (g_client.conn != NULL && twids_conn_valid(g_client.conn)) {
        return 0;
    }
    hook_close_client();
    if (g_next_retry_ms != 0 && twids_now_ms() < g_next_retry_ms) {
        return -1;
    }
    if (twids_client_open(&g_client, g_sock_path, HOOK_TIMEOUT_MS,
                          err, sizeof(err)) != 0) {
        g_next_retry_ms = twids_now_ms() + 2000UL;
        g_client.conn = NULL;
        hook_dbg("daemon unavailable (%s); failing open", err);
        return -1;
    }
    g_next_retry_ms = 0;
    return 0;
}

static int hook_gate(const char *path, const char *argv0)
{
    char comm[TWIDS_COMM_MAX];
    char pidbuf[32];
    char ppidbuf[32];
    char *tokens[6];
    struct twids_frame resp;
    char err[160];
    int allow = 1;

    if (path == NULL || path[0] == '\0') {
        return 1;
    }
    twids_get_comm(twids_getpid(), comm, sizeof(comm));
    twids_snprintf(pidbuf, sizeof(pidbuf), "%ld", twids_getpid());
    twids_snprintf(ppidbuf, sizeof(ppidbuf), "%ld", twids_getppid());

    if (g_lock_ready) {
        twids_mutex_lock(&g_hook_lock);
    }
    if (ensure_client_locked() == 0) {
        tokens[0] = (char *)"check-exec";
        tokens[1] = (char *)path;
        tokens[2] = (char *)(argv0 != NULL ? argv0 : path);
        tokens[3] = comm;
        tokens[4] = pidbuf;
        tokens[5] = ppidbuf;
        err[0] = '\0';
        if (twids_client_request(&g_client, 6, tokens, &resp, HOOK_TIMEOUT_MS,
                                 err, sizeof(err)) == 0) {
            if (resp.flags == TWIDS_DENIED) {
                allow = 0;
            }
            twids_frame_free(&resp);
        } else {
            hook_close_client();
            g_next_retry_ms = twids_now_ms() + 2000UL;
        }
    }
    if (g_lock_ready) {
        twids_mutex_unlock(&g_hook_lock);
    }
    return allow;
}

static void hook_send_event(const char *type, const char *detail)
{
    struct twids_buf b;
    struct twids_frame f;
    char comm[TWIDS_COMM_MAX];

    twids_get_comm(twids_getpid(), comm, sizeof(comm));
    twids_buf_init(&b);
    twids_buf_append_kv(&b, "type", "%s", type);
    twids_buf_append_kv(&b, "pid", "%ld", twids_getpid());
    twids_buf_append_kv(&b, "ppid", "%ld", twids_getppid());
    twids_buf_append_kv(&b, "uid", "%ld", twids_getuid());
    twids_buf_append_kv(&b, "comm", "%s", comm);
    twids_buf_append_kv(&b, "detail", "%s", detail != NULL ? detail : "");

    if (g_lock_ready) {
        twids_mutex_lock(&g_hook_lock);
    }
    if (ensure_client_locked() == 0) {
        twids_frame_init(&f);
        f.type = TWIDS_FRAME_EVENT;
        f.length = (twids_u32)b.len;
        f.payload = b.data;
        if (twids_frame_write(g_client.conn, &f, HOOK_TIMEOUT_MS) != 0) {
            hook_close_client();
            g_next_retry_ms = twids_now_ms() + 2000UL;
        }
    }
    if (g_lock_ready) {
        twids_mutex_unlock(&g_hook_lock);
    }
    twids_buf_free(&b);
}

static void first_token(const char *cmd, char *out, size_t outlen)
{
    size_t n = 0;
    const char *p = cmd;

    while (*p == ' ' || *p == '\t') {
        p++;
    }
    if (*p == '"') {
        p++;
        while (*p != '\0' && *p != '"' && n + 1 < outlen) {
            out[n++] = *p++;
        }
    } else {
        while (*p != '\0' && *p != ' ' && *p != '\t' && n + 1 < outlen) {
            out[n++] = *p++;
        }
    }
    out[n] = '\0';
}

static void wide_to_ansi(const WCHAR *w, char *out, size_t outlen)
{
    int n;

    if (outlen == 0) {
        return;
    }
    out[0] = '\0';
    if (w == NULL) {
        return;
    }
    n = WideCharToMultiByte(CP_ACP, 0, w, -1, out, (int)outlen, NULL, NULL);
    if (n <= 0) {
        out[0] = '\0';
    }
}

static BOOL WINAPI wrap_CreateProcessA(
    LPCSTR app, LPSTR cmd, LPSECURITY_ATTRIBUTES pa, LPSECURITY_ATTRIBUTES ta,
    BOOL inherit, DWORD flags, LPVOID env, LPCSTR cwd,
    LPSTARTUPINFOA si, LPPROCESS_INFORMATION pi)
{
    char token[TWIDS_PATH_MAX];

    token[0] = '\0';
    if (app != NULL && app[0] != '\0') {
        twids_strlcpy(token, app, sizeof(token));
    } else if (cmd != NULL) {
        first_token(cmd, token, sizeof(token));
    }
    if (token[0] != '\0' && !hook_gate(token, cmd != NULL ? cmd : token)) {
        SetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    ORIG_INT(BOOL, FALSE, "CreateProcessA",
             (LPCSTR, LPSTR, LPSECURITY_ATTRIBUTES, LPSECURITY_ATTRIBUTES,
              BOOL, DWORD, LPVOID, LPCSTR, LPSTARTUPINFOA,
              LPPROCESS_INFORMATION),
             (app, cmd, pa, ta, inherit, flags, env, cwd, si, pi));
}

static BOOL WINAPI wrap_CreateProcessW(
    LPCWSTR app, LPWSTR cmd, LPSECURITY_ATTRIBUTES pa, LPSECURITY_ATTRIBUTES ta,
    BOOL inherit, DWORD flags, LPVOID env, LPCWSTR cwd,
    LPSTARTUPINFOW si, LPPROCESS_INFORMATION pi)
{
    char app_a[TWIDS_PATH_MAX];
    char cmd_a[1024];
    char token[TWIDS_PATH_MAX];

    app_a[0] = '\0';
    cmd_a[0] = '\0';
    wide_to_ansi(app, app_a, sizeof(app_a));
    wide_to_ansi(cmd, cmd_a, sizeof(cmd_a));
    if (app_a[0] != '\0') {
        twids_strlcpy(token, app_a, sizeof(token));
    } else {
        first_token(cmd_a, token, sizeof(token));
    }
    if (token[0] != '\0' && !hook_gate(token, cmd_a[0] ? cmd_a : token)) {
        SetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    ORIG_INT(BOOL, FALSE, "CreateProcessW",
             (LPCWSTR, LPWSTR, LPSECURITY_ATTRIBUTES, LPSECURITY_ATTRIBUTES,
              BOOL, DWORD, LPVOID, LPCWSTR, LPSTARTUPINFOW,
              LPPROCESS_INFORMATION),
             (app, cmd, pa, ta, inherit, flags, env, cwd, si, pi));
}

static UINT WINAPI wrap_WinExec(LPCSTR cmd, UINT show)
{
    char token[TWIDS_PATH_MAX];

    token[0] = '\0';
    if (cmd != NULL) {
        first_token(cmd, token, sizeof(token));
    }
    if (token[0] != '\0' && !hook_gate(token, cmd)) {
        SetLastError(ERROR_ACCESS_DENIED);
        return (UINT)ERROR_ACCESS_DENIED;
    }
    ORIG_INT(UINT, 0, "WinExec", (LPCSTR, UINT), (cmd, show));
}

static HINSTANCE WINAPI wrap_ShellExecuteA(HWND hwnd, LPCSTR op, LPCSTR file,
                                           LPCSTR params, LPCSTR dir,
                                           INT show)
{
    char detail[256];
    if (file != NULL && file[0] != '\0') {
        if (!hook_gate(file, file)) {
            SetLastError(ERROR_ACCESS_DENIED);
            return (HINSTANCE)SE_ERR_ACCESSDENIED;
        }
    }
    twids_snprintf(detail, sizeof(detail), "shell file=%s",
                   file != NULL ? file : "?");
    hook_send_event("gui-open", detail);
    ORIG_INT(HINSTANCE, (HINSTANCE)SE_ERR_FNF, "ShellExecuteA",
             (HWND, LPCSTR, LPCSTR, LPCSTR, LPCSTR, INT),
             (hwnd, op, file, params, dir, show));
}

static HINSTANCE WINAPI wrap_ShellExecuteW(HWND hwnd, LPCWSTR op,
                                           LPCWSTR file, LPCWSTR params,
                                           LPCWSTR dir, INT show)
{
    char file_a[TWIDS_PATH_MAX];
    char detail[320];

    wide_to_ansi(file, file_a, sizeof(file_a));
    if (file_a[0] != '\0') {
        if (!hook_gate(file_a, file_a)) {
            SetLastError(ERROR_ACCESS_DENIED);
            return (HINSTANCE)SE_ERR_ACCESSDENIED;
        }
    }
    twids_snprintf(detail, sizeof(detail), "shell file=%s",
                   file_a[0] ? file_a : "?");
    hook_send_event("gui-open", detail);
    ORIG_INT(HINSTANCE, (HINSTANCE)SE_ERR_FNF, "ShellExecuteW",
             (HWND, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, INT),
             (hwnd, op, file, params, dir, show));
}

static int wrap_system(const char *cmd)
{
    if (cmd != NULL && !hook_gate("cmd.exe", cmd)) {
        return -1;
    }
    ORIG_INT(int, -1, "system", (const char *), (cmd));
}

static void hook_atexit(void);
BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved);

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
    const char *s;
    char err[256];

    (void)inst;
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);
        s = getenv("TWIDS_SOCKET");
        if (s != NULL && s[0] != '\0') {
            twids_strlcpy(g_sock_path, s, sizeof(g_sock_path));
        } else {
            twids_strlcpy(g_sock_path, TWIDS_DEFAULT_SOCKET,
                          sizeof(g_sock_path));
        }
        g_debug = getenv("TWIDS_HOOK_DEBUG") != NULL ? 1 : 0;
        if (twids_mutex_init(&g_hook_lock) == 0) {
            g_lock_ready = 1;
        }
        memset(&g_client, 0, sizeof(g_client));
        init_targets();
        err[0] = '\0';
        if (twids_hook_install(g_targets, N_TARGETS, err, sizeof(err)) < 0) {
            hook_dbg("IAT hook install failed: %s", err);
        } else {
            hook_dbg("IAT hooks installed");
        }
        atexit(hook_atexit);
    }
    return TRUE;
}

static void hook_atexit(void)
{
    hook_send_event("exit", "kind=atexit");
}

#endif /* TWIDS_OS_WINDOWS */
