/*
 * TWIDS - Unix domain socket transport.
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#include "twids/ipc.h"

#ifndef TWIDS_OS_WINDOWS

#include <errno.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

struct twids_conn {
    twids_socket_t fd;
};

struct twids_listener {
    twids_socket_t fd;
    char path[TWIDS_PATH_MAX];
};

static int mkdir_parents(const char *path, char *err, size_t errlen)
{
    char tmp[TWIDS_PATH_MAX];
    char *p;
    size_t n;

    twids_strlcpy(tmp, path, sizeof(tmp));
    p = strrchr(tmp, '/');
    if (p == NULL || p == tmp) {
        return 0;
    }
    *p = '\0';
    for (p = tmp + 1; *p != '\0'; p++) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(tmp, 0755) != 0 && errno != EEXIST) {
                twids_snprintf(err, errlen, "mkdir %s: %s", tmp,
                               strerror(errno));
                return -1;
            }
            *p = '/';
        }
    }
    if (mkdir(tmp, 0755) != 0 && errno != EEXIST) {
        twids_snprintf(err, errlen, "mkdir %s: %s", tmp, strerror(errno));
        return -1;
    }
    n = strlen(tmp);
    (void)n;
    return 0;
}

static int set_socket_timeouts(twids_socket_t fd)
{
    if (twids_sock_set_nonblock(fd, 1) != 0) {
        return -1;
    }
    twids_sock_set_cloexec(fd);
    return 0;
}

twids_conn_t *twids_conn_connect(const char *path, int timeout_ms,
                                 char *err, size_t errlen)
{
    twids_socket_t fd;
    struct sockaddr_un addr;
    twids_conn_t *c;
    int rc;

    if (path == NULL || strlen(path) >= sizeof(addr.sun_path)) {
        twids_strlcpy(err, "socket path too long", errlen);
        return NULL;
    }
    fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) {
        twids_snprintf(err, errlen, "socket: %s", strerror(errno));
        return NULL;
    }
    if (set_socket_timeouts(fd) != 0) {
        twids_snprintf(err, errlen, "fcntl: %s", strerror(errno));
        twids_sock_close(fd);
        return NULL;
    }
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    twids_strlcpy(addr.sun_path, path, sizeof(addr.sun_path));

    rc = connect(fd, (struct sockaddr *)&addr, (socklen_t)sizeof(addr));
    if (rc != 0) {
        if (errno == EINPROGRESS || errno == EAGAIN) {
            int soerr = 0;
            socklen_t slen = sizeof(soerr);
            rc = twids_sock_wait(fd, 1, timeout_ms);
            if (rc <= 0) {
                twids_strlcpy(err, rc == 0 ? "connect timed out" :
                                            "connect failed", errlen);
                twids_sock_close(fd);
                return NULL;
            }
            if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &soerr, &slen) != 0 ||
                soerr != 0) {
                twids_snprintf(err, errlen, "connect: %s",
                               strerror(soerr != 0 ? soerr : errno));
                twids_sock_close(fd);
                return NULL;
            }
        } else {
            twids_snprintf(err, errlen, "connect %s: %s", path,
                           strerror(errno));
            twids_sock_close(fd);
            return NULL;
        }
    }
    c = (twids_conn_t *)malloc(sizeof(*c));
    if (c == NULL) {
        twids_strlcpy(err, "out of memory", errlen);
        twids_sock_close(fd);
        return NULL;
    }
    c->fd = fd;
    return c;
}

void twids_conn_close(twids_conn_t *c)
{
    if (c == NULL) {
        return;
    }
    twids_sock_close(c->fd);
    free(c);
}

int twids_conn_valid(const twids_conn_t *c)
{
    return c != NULL && c->fd >= 0;
}

int twids_conn_read(twids_conn_t *c, void *buf, size_t len, int timeout_ms)
{
    int rc;
    int n;

    if (c == NULL || c->fd < 0 || len == 0) {
        return -1;
    }
    for (;;) {
        rc = twids_sock_wait(c->fd, 0, timeout_ms);
        if (rc <= 0) {
            return rc;
        }
        n = twids_sock_recv(c->fd, buf, len);
        if (n < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                continue;
            }
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        return n == 0 ? -1 : n;
    }
}

int twids_conn_write(twids_conn_t *c, const void *buf, size_t len,
                     int timeout_ms)
{
    int rc;
    int n;

    if (c == NULL || c->fd < 0 || len == 0) {
        return -1;
    }
    for (;;) {
        rc = twids_sock_wait(c->fd, 1, timeout_ms);
        if (rc <= 0) {
            return rc;
        }
        n = twids_sock_send(c->fd, buf, len);
        if (n < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                continue;
            }
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        return n;
    }
}

long twids_conn_peer_uid(twids_conn_t *c)
{
    if (c == NULL) {
        return -1;
    }
    return twids_sock_peer_uid(c->fd);
}

twids_listener_t *twids_listener_open(const char *path, char *err, size_t errlen)
{
    twids_socket_t fd;
    struct sockaddr_un addr;
    struct stat st;
    twids_listener_t *l;

    if (path == NULL || strlen(path) >= sizeof(addr.sun_path)) {
        twids_strlcpy(err, "socket path too long", errlen);
        return NULL;
    }
    if (mkdir_parents(path, err, errlen) != 0) {
        return NULL;
    }
    if (stat(path, &st) == 0) {
        if (!S_ISSOCK(st.st_mode)) {
            twids_snprintf(err, errlen, "%s exists and is not a socket", path);
            return NULL;
        }
        if (unlink(path) != 0) {
            twids_snprintf(err, errlen, "unlink %s: %s", path,
                           strerror(errno));
            return NULL;
        }
    }
    fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) {
        twids_snprintf(err, errlen, "socket: %s", strerror(errno));
        return NULL;
    }
    if (set_socket_timeouts(fd) != 0) {
        twids_snprintf(err, errlen, "fcntl: %s", strerror(errno));
        twids_sock_close(fd);
        return NULL;
    }
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    twids_strlcpy(addr.sun_path, path, sizeof(addr.sun_path));
    if (bind(fd, (struct sockaddr *)&addr, (socklen_t)sizeof(addr)) != 0) {
        twids_snprintf(err, errlen, "bind %s: %s", path, strerror(errno));
        twids_sock_close(fd);
        return NULL;
    }
    if (chmod(path, 0660) != 0) {
        /* Non fatal, but worth knowing about. */
        twids_snprintf(err, errlen, "chmod %s: %s", path, strerror(errno));
    }
    if (listen(fd, 32) != 0) {
        twids_snprintf(err, errlen, "listen: %s", strerror(errno));
        twids_sock_close(fd);
        unlink(path);
        return NULL;
    }
    l = (twids_listener_t *)malloc(sizeof(*l));
    if (l == NULL) {
        twids_strlcpy(err, "out of memory", errlen);
        twids_sock_close(fd);
        unlink(path);
        return NULL;
    }
    l->fd = fd;
    twids_strlcpy(l->path, path, sizeof(l->path));
    return l;
}

twids_conn_t *twids_listener_accept(twids_listener_t *l, int timeout_ms)
{
    twids_socket_t fd;
    twids_conn_t *c;

    if (l == NULL) {
        return NULL;
    }
    if (twids_sock_wait(l->fd, 0, timeout_ms) <= 0) {
        return NULL;
    }
    fd = accept(l->fd, NULL, NULL);
    if (fd < 0) {
        return NULL;
    }
    if (set_socket_timeouts(fd) != 0) {
        twids_sock_close(fd);
        return NULL;
    }
    c = (twids_conn_t *)malloc(sizeof(*c));
    if (c == NULL) {
        twids_sock_close(fd);
        return NULL;
    }
    c->fd = fd;
    return c;
}

void twids_listener_close(twids_listener_t *l)
{
    if (l == NULL) {
        return;
    }
    twids_sock_close(l->fd);
    unlink(l->path);
    free(l);
}

const char *twids_listener_path(const twids_listener_t *l)
{
    return l != NULL ? l->path : "";
}

#endif /* !TWIDS_OS_WINDOWS */
