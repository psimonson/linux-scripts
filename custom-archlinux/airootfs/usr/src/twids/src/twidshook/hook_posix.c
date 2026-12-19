/*
 * TWIDS - LD_PRELOAD hook library for POSIX systems (Linux, Android).
 *
 * The GOT hook engine redirects every PLT/GOT reference to exec*, fork,
 * posix_spawn, system, popen and the X11/Wayland display functions to the
 * wrappers below.  Every decision is reported to twidsd over the local IPC
 * socket; when the daemon unreachable the wrappers fail open so a crashed
 * daemon can never brick the machine.
 *
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#include "twids.h"

#include <dlfcn.h>
#include <errno.h>
#include <pthread.h>
#include <spawn.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define HOOK_TIMEOUT_MS 300

static char g_sock_path[TWIDS_PATH_MAX];
static twids_client_t g_client;
static twids_mutex_t g_hook_lock;
static int g_lock_ready = 0;
static unsigned long g_next_retry_ms = 0;
static int g_debug = 0;

static int wrap_execve(const char *path, char *const argv[],
                       char *const envp[]);
static int wrap_execv(const char *path, char *const argv[]);
static int wrap_execvp(const char *file, char *const argv[]);
static int wrap_execvpe(const char *file, char *const argv[],
                        char *const envp[]);
static int wrap_execl(const char *path, const char *arg, ...);
static int wrap_execlp(const char *file, const char *arg, ...);
static pid_t wrap_fork(void);
static int wrap_posix_spawn(pid_t *pid, const char *path,
                            const posix_spawn_file_actions_t *fa,
                            const posix_spawnattr_t *attr,
                            char *const argv[], char *const envp[]);
static int wrap_posix_spawnp(pid_t *pid, const char *file,
                             const posix_spawn_file_actions_t *fa,
                             const posix_spawnattr_t *attr,
                             char *const argv[], char *const envp[]);
static int wrap_system(const char *cmd);
static FILE *wrap_popen(const char *cmd, const char *type);
static void *wrap_XOpenDisplay(const char *name);
static int wrap_XCloseDisplay(void *dpy);
static void *wrap_wl_display_connect(const char *name);
static void wrap_wl_display_disconnect(void *dpy);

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
    { "execve", NULL, NULL, 0 },
    { "execv", NULL, NULL, 0 },
    { "execvp", NULL, NULL, 0 },
    { "execvpe", NULL, NULL, 0 },
    { "execl", NULL, NULL, 0 },
    { "execlp", NULL, NULL, 0 },
    { "fork", NULL, NULL, 0 },
    { "posix_spawn", NULL, NULL, 0 },
    { "posix_spawnp", NULL, NULL, 0 },
    { "system", NULL, NULL, 0 },
    { "popen", NULL, NULL, 0 },
    { "XOpenDisplay", NULL, NULL, 0 },
    { "XCloseDisplay", NULL, NULL, 0 },
    { "wl_display_connect", NULL, NULL, 0 },
    { "wl_display_disconnect", NULL, NULL, 0 },
};

#define N_TARGETS ((int)(sizeof(g_targets) / sizeof(g_targets[0])))

static void *dlsym_noload(const char *lib, const char *name)
{
    void *h;
    void *p;

    h = dlopen(lib, RTLD_LAZY | RTLD_NOLOAD);
    if (h == NULL) {
        return NULL;
    }
    p = dlsym(h, name);
    dlclose(h);
    return p;
}

static void *resolve_original(const char *name)
{
    void *p;

    p = dlsym(RTLD_NEXT, name);
    if (p != NULL) {
        return p;
    }
#if defined(__ANDROID__)
    p = dlsym_noload("libc.so", name);
#else
    p = dlsym_noload("libc.so.6", name);
    if (p == NULL) {
        p = dlsym_noload("libc.so", name);
    }
    if (p == NULL) {
        p = dlsym_noload("libX11.so.6", name);
    }
    if (p == NULL) {
        p = dlsym_noload("libwayland-client.so.0", name);
    }
#endif
    return p;
}

static void init_targets(void)
{
    int i;

    g_targets[0].replacement = FP(wrap_execve);
    g_targets[1].replacement = FP(wrap_execv);
    g_targets[2].replacement = FP(wrap_execvp);
    g_targets[3].replacement = FP(wrap_execvpe);
    g_targets[4].replacement = FP(wrap_execl);
    g_targets[5].replacement = FP(wrap_execlp);
    g_targets[6].replacement = FP(wrap_fork);
    g_targets[7].replacement = FP(wrap_posix_spawn);
    g_targets[8].replacement = FP(wrap_posix_spawnp);
    g_targets[9].replacement = FP(wrap_system);
    g_targets[10].replacement = FP(wrap_popen);
    g_targets[11].replacement = FP(wrap_XOpenDisplay);
    g_targets[12].replacement = FP(wrap_XCloseDisplay);
    g_targets[13].replacement = FP(wrap_wl_display_connect);
    g_targets[14].replacement = FP(wrap_wl_display_disconnect);

    /*
     * Resolve originals from this wrapper object.  RTLD_NEXT is relative to
     * the calling object, so doing this here (rather than inside libtwids)
     * starts the loader search after our interposer.  When the library was
     * loaded after libc (for example with dlopen from the Android app) we
     * fall back to the libc / GUI library handle directly.
     */
    for (i = 0; i < N_TARGETS; i++) {
        g_targets[i].original = resolve_original(g_targets[i].name);
    }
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

#define ORIG_INT(ret, name, params, args) \
    do { \
        union { void *p; ret (*f) params; } u_; \
        u_.p = twids_orig(name); \
        if (u_.f == NULL) { \
            errno = ENOSYS; \
            return (ret)-1; \
        } \
        return u_.f args; \
    } while (0)

#define ORIG_PTR(name, params, args) \
    do { \
        union { void *p; void *(*f) params; } u_; \
        u_.p = twids_orig(name); \
        if (u_.f == NULL) { \
            errno = ENOSYS; \
            return NULL; \
        } \
        return u_.f args; \
    } while (0)

#define ORIG_VOID(name, params, args) \
    do { \
        union { void *p; void (*f) params; } u_; \
        u_.p = twids_orig(name); \
        if (u_.f == NULL) { \
            return; \
        } \
        u_.f args; \
        return; \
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

static void hook_atfork_child(void)
{
    /* Never reuse the parent's socket or a possibly-locked mutex. */
    g_client.conn = NULL;
    g_next_retry_ms = 0;
    if (g_lock_ready) {
        memset(&g_hook_lock, 0, sizeof(g_hook_lock));
        twids_mutex_init(&g_hook_lock);
    }
}

/* Returns 1 to allow, 0 to deny. */
static int hook_gate(const char *path, const char *argv0)
{
    char comm[TWIDS_COMM_MAX];
    char pidbuf[32];
    char ppidbuf[32];
    char *tokens[6];
    struct twids_frame resp;
    char err[160];
    int allow = 1;

    if (path == NULL) {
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
                hook_dbg("exec denied: %s (%s)", path,
                         resp.payload != NULL ? resp.payload : "");
            }
            twids_frame_free(&resp);
        } else {
            hook_dbg("check-exec failed (%s); failing open", err);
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

static void hook_atexit(void)
{
    hook_send_event("exit", "kind=atexit");
}

/* ------------------------------------------------------------------ */
/* exec family                                                        */
/* ------------------------------------------------------------------ */

static int wrap_execve(const char *path, char *const argv[],
                       char *const envp[])
{
    if (!hook_gate(path, argv != NULL && argv[0] != NULL ? argv[0] : path)) {
        errno = EACCES;
        return -1;
    }
    ORIG_INT(int, "execve",
             (const char *, char *const[], char *const[]),
             (path, argv, envp));
}

static int wrap_execv(const char *path, char *const argv[])
{
    if (!hook_gate(path, argv != NULL && argv[0] != NULL ? argv[0] : path)) {
        errno = EACCES;
        return -1;
    }
    ORIG_INT(int, "execv", (const char *, char *const[]), (path, argv));
}

static int wrap_execvp(const char *file, char *const argv[])
{
    if (!hook_gate(file, argv != NULL && argv[0] != NULL ? argv[0] : file)) {
        errno = EACCES;
        return -1;
    }
    ORIG_INT(int, "execvp", (const char *, char *const[]), (file, argv));
}

static int wrap_execvpe(const char *file, char *const argv[],
                        char *const envp[])
{
    if (!hook_gate(file, argv != NULL && argv[0] != NULL ? argv[0] : file)) {
        errno = EACCES;
        return -1;
    }
    ORIG_INT(int, "execvpe",
             (const char *, char *const[], char *const[]),
             (file, argv, envp));
}

static int build_argv(char *argv[64], const char *arg, va_list ap)
{
    int n = 0;

    argv[n++] = (char *)arg;
    if (arg == NULL) {
        return n;
    }
    while (n < 63) {
        char *a = va_arg(ap, char *);
        argv[n++] = a;
        if (a == NULL) {
            break;
        }
    }
    argv[63] = NULL;
    if (n < 64) {
        argv[n] = NULL;
    }
    return n;
}

static int wrap_execl(const char *path, const char *arg, ...)
{
    char *argv[64];
    va_list ap;

    va_start(ap, arg);
    build_argv(argv, arg, ap);
    va_end(ap);
    if (!hook_gate(path, argv[0] != NULL ? argv[0] : path)) {
        errno = EACCES;
        return -1;
    }
    ORIG_INT(int, "execv", (const char *, char *const[]), (path, argv));
}

static int wrap_execlp(const char *file, const char *arg, ...)
{
    char *argv[64];
    va_list ap;

    va_start(ap, arg);
    build_argv(argv, arg, ap);
    va_end(ap);
    if (!hook_gate(file, argv[0] != NULL ? argv[0] : file)) {
        errno = EACCES;
        return -1;
    }
    ORIG_INT(int, "execvp", (const char *, char *const[]), (file, argv));
}

static pid_t wrap_fork(void)
{
    hook_send_event("fork", "kind=fork");
    ORIG_INT(pid_t, "fork", (void), ());
}

static int wrap_posix_spawn(pid_t *pid, const char *path,
                            const posix_spawn_file_actions_t *fa,
                            const posix_spawnattr_t *attr,
                            char *const argv[], char *const envp[])
{
    if (!hook_gate(path, argv != NULL && argv[0] != NULL ? argv[0] : path)) {
        return EACCES;
    }
    ORIG_INT(int, "posix_spawn",
             (pid_t *, const char *, const posix_spawn_file_actions_t *,
              const posix_spawnattr_t *, char *const[], char *const[]),
             (pid, path, fa, attr, argv, envp));
}

static int wrap_posix_spawnp(pid_t *pid, const char *file,
                             const posix_spawn_file_actions_t *fa,
                             const posix_spawnattr_t *attr,
                             char *const argv[], char *const envp[])
{
    if (!hook_gate(file, argv != NULL && argv[0] != NULL ? argv[0] : file)) {
        return EACCES;
    }
    ORIG_INT(int, "posix_spawnp",
             (pid_t *, const char *, const posix_spawn_file_actions_t *,
              const posix_spawnattr_t *, char *const[], char *const[]),
             (pid, file, fa, attr, argv, envp));
}

static int wrap_system(const char *cmd)
{
    if (cmd != NULL && !hook_gate("/bin/sh", cmd)) {
        errno = EACCES;
        return -1;
    }
    ORIG_INT(int, "system", (const char *), (cmd));
}

static FILE *wrap_popen(const char *cmd, const char *type)
{
    if (cmd != NULL && !hook_gate("/bin/sh", cmd)) {
        errno = EACCES;
        return NULL;
    }
    ORIG_PTR("popen", (const char *, const char *), (cmd, type));
}

/* ------------------------------------------------------------------ */
/* GUI session creation / teardown (X11 and Wayland)                  */
/* ------------------------------------------------------------------ */

static void *wrap_XOpenDisplay(const char *name)
{
    char detail[160];
    twids_snprintf(detail, sizeof(detail), "toolkit=x11 display=%s",
                   name != NULL ? name : "$DISPLAY");
    hook_send_event("gui-open", detail);
    ORIG_PTR("XOpenDisplay", (const char *), (name));
}

static int wrap_XCloseDisplay(void *dpy)
{
    hook_send_event("gui-close", "toolkit=x11");
    ORIG_INT(int, "XCloseDisplay", (void *), (dpy));
}

static void *wrap_wl_display_connect(const char *name)
{
    char detail[160];
    twids_snprintf(detail, sizeof(detail), "toolkit=wayland display=%s",
                   name != NULL ? name : "$WAYLAND_DISPLAY");
    hook_send_event("gui-open", detail);
    ORIG_PTR("wl_display_connect", (const char *), (name));
}

static void wrap_wl_display_disconnect(void *dpy)
{
    hook_send_event("gui-close", "toolkit=wayland");
    ORIG_VOID("wl_display_disconnect", (void *), (dpy));
}

/* ------------------------------------------------------------------ */
/* constructor                                                        */
/* ------------------------------------------------------------------ */

void twids_hook_ctor(void) __attribute__((constructor));

void twids_hook_ctor(void)
{
    const char *s;
    char err[256];

    s = getenv("TWIDS_SOCKET");
    if (s != NULL && s[0] != '\0') {
        twids_strlcpy(g_sock_path, s, sizeof(g_sock_path));
    } else {
        twids_strlcpy(g_sock_path, TWIDS_DEFAULT_SOCKET, sizeof(g_sock_path));
    }
    g_debug = getenv("TWIDS_HOOK_DEBUG") != NULL ? 1 : 0;
    if (twids_mutex_init(&g_hook_lock) == 0) {
        g_lock_ready = 1;
    }
    memset(&g_client, 0, sizeof(g_client));
    init_targets();
    pthread_atfork(NULL, NULL, hook_atfork_child);

    err[0] = '\0';
    if (twids_hook_install(g_targets, N_TARGETS, err, sizeof(err)) < 0) {
        if (strstr(err, "no matching GOT entries") == NULL) {
            hook_dbg("GOT hook install failed: %s", err);
        } else {
            hook_dbg("no matching GOT entries in this process; nothing to hook");
        }
    } else {
        hook_dbg("GOT hooks installed (%s)", twids_hook_engine_name());
    }
    atexit(hook_atexit);
}
