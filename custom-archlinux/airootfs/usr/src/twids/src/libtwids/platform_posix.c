/*
 * TWIDS - POSIX platform layer (Linux, Android, BSD-ish).
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#include "twids/platform.h"
#include "twids/buf.h"

#ifndef TWIDS_OS_WINDOWS

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

int twids_net_init(void)
{
    return 0;
}

void twids_net_cleanup(void)
{
}

int twids_sock_close(twids_socket_t s)
{
    if (s < 0) {
        return 0;
    }
    return close(s);
}

int twids_sock_errno(void)
{
    return errno;
}

void twids_sock_strerror(int err, char *buf, size_t buflen)
{
    const char *s;

    s = strerror(err);
    if (s == NULL) {
        s = "unknown error";
    }
    twids_strlcpy(buf, s, buflen);
}

int twids_sock_set_nonblock(twids_socket_t s, int on)
{
    int flags;

    flags = fcntl(s, F_GETFL, 0);
    if (flags < 0) {
        return -1;
    }
    if (on) {
        flags |= O_NONBLOCK;
    } else {
        flags &= ~O_NONBLOCK;
    }
    return fcntl(s, F_SETFL, flags);
}

int twids_sock_set_cloexec(twids_socket_t s)
{
    int flags;

    flags = fcntl(s, F_GETFD, 0);
    if (flags < 0) {
        return -1;
    }
    return fcntl(s, F_SETFD, flags | FD_CLOEXEC);
}

int twids_sock_send(twids_socket_t s, const void *buf, size_t len)
{
    int flags = 0;
#ifdef MSG_NOSIGNAL
    flags |= MSG_NOSIGNAL;
#endif
    return (int)send(s, buf, len, flags);
}

int twids_sock_recv(twids_socket_t s, void *buf, size_t len)
{
    return (int)recv(s, buf, len, 0);
}

int twids_sock_wait(twids_socket_t s, int for_write, int timeout_ms)
{
    struct pollfd pfd;
    int rc;

    pfd.fd = s;
    pfd.events = (short)(for_write ? POLLOUT : POLLIN);
    pfd.revents = 0;
    do {
        rc = poll(&pfd, 1, timeout_ms);
    } while (rc < 0 && errno == EINTR);
    if (rc == 0) {
        return 0;
    }
    if (rc < 0) {
        return -1;
    }
    if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) {
        /* A hangup can still carry final data; let the caller read it. */
        if (!(pfd.revents & (POLLIN | POLLOUT))) {
            return -1;
        }
    }
    return 1;
}

long twids_sock_peer_uid(twids_socket_t s)
{
#if defined(SO_PEERCRED) && (defined(__linux__) || defined(__ANDROID__))
    struct ucred cred;
    socklen_t len = sizeof(cred);
    if (getsockopt(s, SOL_SOCKET, SO_PEERCRED, &cred, &len) == 0) {
        return (long)cred.uid;
    }
    return -1;
#elif defined(HAVE_GETPEEREID)
    uid_t uid;
    gid_t gid;
    if (getpeereid(s, &uid, &gid) == 0) {
        return (long)uid;
    }
    return -1;
#else
    (void)s;
    return -1;
#endif
}

long twids_getpid(void)
{
    return (long)getpid();
}

long twids_getppid(void)
{
    return (long)getppid();
}

long twids_getuid(void)
{
    return (long)geteuid();
}

int twids_get_comm(long pid, char *out, size_t outlen)
{
    char path[64];
    FILE *fp;
    char line[128];

    if (outlen == 0) {
        return -1;
    }
    out[0] = '\0';
#if defined(__linux__) || defined(__ANDROID__)
    twids_snprintf(path, sizeof(path), "/proc/%ld/comm", pid);
    fp = fopen(path, "r");
    if (fp != NULL) {
        if (fgets(line, (int)sizeof(line), fp) != NULL) {
            twids_trim(line);
            twids_strlcpy(out, line, outlen);
        }
        fclose(fp);
        if (out[0] != '\0') {
            return 0;
        }
    }
#endif
    twids_strlcpy(out, "?", outlen);
    return -1;
}

int twids_is_admin(void)
{
    return geteuid() == 0;
}

unsigned long twids_now_ms(void)
{
#if defined(CLOCK_MONOTONIC)
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0) {
        return (unsigned long)ts.tv_sec * 1000UL +
               (unsigned long)(ts.tv_nsec / 1000000L);
    }
#endif
    {
        struct timeval tv;
        gettimeofday(&tv, NULL);
        return (unsigned long)tv.tv_sec * 1000UL +
               (unsigned long)(tv.tv_usec / 1000L);
    }
}

unsigned long twids_now_sec(void)
{
    return (unsigned long)time(NULL);
}

void twids_sleep_ms(unsigned long ms)
{
    struct timespec ts;
    ts.tv_sec = (time_t)(ms / 1000UL);
    ts.tv_nsec = (long)((ms % 1000UL) * 1000000UL);
    while (nanosleep(&ts, &ts) != 0 && errno == EINTR) {
        /* resume */
    }
}

int twids_mutex_init(twids_mutex_t *m)
{
    return pthread_mutex_init(m, NULL) == 0 ? 0 : -1;
}

void twids_mutex_destroy(twids_mutex_t *m)
{
    pthread_mutex_destroy(m);
}

void twids_mutex_lock(twids_mutex_t *m)
{
    pthread_mutex_lock(m);
}

void twids_mutex_unlock(twids_mutex_t *m)
{
    pthread_mutex_unlock(m);
}

int twids_thread_create(twids_thread_t *t, void *(*fn)(void *), void *arg)
{
    return pthread_create(t, NULL, fn, arg) == 0 ? 0 : -1;
}

int twids_thread_join(twids_thread_t t)
{
    return pthread_join(t, NULL) == 0 ? 0 : -1;
}

int twids_thread_detach(twids_thread_t t)
{
    return pthread_detach(t) == 0 ? 0 : -1;
}

void twids_thread_exit(void)
{
    pthread_exit(NULL);
}

int twids_vsnprintf(char *buf, size_t len, const char *fmt, va_list ap)
{
    return vsnprintf(buf, len, fmt, ap);
}

int twids_snprintf(char *buf, size_t len, const char *fmt, ...)
{
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = vsnprintf(buf, len, fmt, ap);
    va_end(ap);
    return n;
}

twids_u32 twids_random_u32(void)
{
    unsigned int v;
    FILE *fp;

    fp = fopen("/dev/urandom", "rb");
    if (fp != NULL) {
        if (fread(&v, 1, sizeof(v), fp) == sizeof(v)) {
            fclose(fp);
            return (twids_u32)v;
        }
        fclose(fp);
    }
    v = (unsigned int)time(NULL) ^ (unsigned int)getpid();
    return (twids_u32)(v * 2654435761U);
}

/* ---------------------------------------------------------------------- */
/* System wide hook deployment                                            */
/* ---------------------------------------------------------------------- */

#if defined(__ANDROID__)
int twids_platform_install_hooks(const char *hook_path, char *err, size_t errlen)
{
    (void)hook_path;
    twids_strlcpy(err, "Android does not support /etc/ld.so.preload; "
                       "use twidsctl launch", errlen);
    return -1;
}

int twids_platform_uninstall_hooks(const char *hook_path, char *err, size_t errlen)
{
    (void)hook_path;
    twids_strlcpy(err, "not supported on Android", errlen);
    return -1;
}

int twids_platform_hooks_installed(const char *hook_path)
{
    (void)hook_path;
    return 0;
}
#else
static int read_whole_file(const char *path, struct twids_buf *out)
{
    FILE *fp;
    char tmp[1024];
    size_t n;

    fp = fopen(path, "r");
    if (fp == NULL) {
        return -1;
    }
    while ((n = fread(tmp, 1, sizeof(tmp), fp)) > 0) {
        if (twids_buf_appendn(out, tmp, n) != 0) {
            fclose(fp);
            return -1;
        }
    }
    fclose(fp);
    return 0;
}

int twids_platform_install_hooks(const char *hook_path, char *err, size_t errlen)
{
    struct twids_buf b;
    FILE *fp;

    if (!twids_is_admin()) {
        twids_strlcpy(err, "root privileges required for /etc/ld.so.preload",
                      errlen);
        return -1;
    }
    twids_buf_init(&b);
    if (read_whole_file("/etc/ld.so.preload", &b) != 0) {
        twids_buf_reset(&b);
    }
    if (strstr(twids_buf_cstr(&b), hook_path) != NULL) {
        twids_buf_free(&b);
        twids_strlcpy(err, "hook library is already installed", errlen);
        return 0;
    }
    if (b.len > 0 && b.data[b.len - 1] != '\n') {
        twids_buf_append(&b, "\n");
    }
    twids_buf_append(&b, hook_path);
    twids_buf_append(&b, "\n");
    fp = fopen("/etc/ld.so.preload", "w");
    if (fp == NULL) {
        twids_buf_free(&b);
        twids_strlcpy(err, "cannot write /etc/ld.so.preload", errlen);
        return -1;
    }
    fwrite(b.data, 1, b.len, fp);
    fclose(fp);
    twids_buf_free(&b);
    return 0;
}

int twids_platform_uninstall_hooks(const char *hook_path, char *err, size_t errlen)
{
    struct twids_buf in;
    struct twids_buf out;
    char *line;
    char *save;
    FILE *fp;
    int removed = 0;

    if (!twids_is_admin()) {
        twids_strlcpy(err, "root privileges required for /etc/ld.so.preload",
                      errlen);
        return -1;
    }
    twids_buf_init(&in);
    twids_buf_init(&out);
    if (read_whole_file("/etc/ld.so.preload", &in) != 0) {
        twids_buf_free(&in);
        twids_strlcpy(err, "cannot read /etc/ld.so.preload", errlen);
        return -1;
    }
    line = strtok_r(in.data, "\n", &save);
    while (line != NULL) {
        if (strcmp(line, hook_path) == 0) {
            removed = 1;
        } else if (*line != '\0') {
            twids_buf_append(&out, line);
            twids_buf_append(&out, "\n");
        }
        line = strtok_r(NULL, "\n", &save);
    }
    if (!removed) {
        twids_buf_free(&in);
        twids_buf_free(&out);
        twids_strlcpy(err, "hook library is not installed", errlen);
        return 0;
    }
    fp = fopen("/etc/ld.so.preload", "w");
    if (fp == NULL) {
        twids_buf_free(&in);
        twids_buf_free(&out);
        twids_strlcpy(err, "cannot write /etc/ld.so.preload", errlen);
        return -1;
    }
    if (out.len > 0) {
        fwrite(out.data, 1, out.len, fp);
    }
    fclose(fp);
    twids_buf_free(&in);
    twids_buf_free(&out);
    return 0;
}

int twids_platform_hooks_installed(const char *hook_path)
{
    struct twids_buf b;
    int found;

    twids_buf_init(&b);
    if (read_whole_file("/etc/ld.so.preload", &b) != 0) {
        twids_buf_free(&b);
        return 0;
    }
    found = strstr(twids_buf_cstr(&b), hook_path) != NULL;
    twids_buf_free(&b);
    return found;
}
#endif

int twids_platform_inject(const char *hook_path, long pid,
                          char *err, size_t errlen)
{
    (void)hook_path;
    (void)pid;
    twids_strlcpy(err,
        "in-process injection is not implemented on this platform; "
        "start the program with 'twidsctl launch' or install the preload hook",
        errlen);
    return -1;
}

#endif /* !TWIDS_OS_WINDOWS */
