/*
 * TWIDS - POSIX daemonization.
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#include "daemon_int.h"

#ifndef TWIDS_OS_WINDOWS

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

int twidsd_daemonize(const char *pidfile, char *err, size_t errlen)
{
    pid_t pid;
    int fd;

    (void)pidfile;
    pid = fork();
    if (pid < 0) {
        twids_snprintf(err, errlen, "fork: %s", strerror(errno));
        return -1;
    }
    if (pid > 0) {
        _exit(0);
    }
    if (setsid() < 0) {
        twids_snprintf(err, errlen, "setsid: %s", strerror(errno));
        return -1;
    }
    signal(SIGHUP, SIG_IGN);
    pid = fork();
    if (pid < 0) {
        twids_snprintf(err, errlen, "fork: %s", strerror(errno));
        return -1;
    }
    if (pid > 0) {
        _exit(0);
    }
    umask(027);
    if (chdir("/") != 0) {
        /* non fatal */
    }
    fd = open("/dev/null", O_RDWR);
    if (fd >= 0) {
        dup2(fd, STDIN_FILENO);
        dup2(fd, STDOUT_FILENO);
        dup2(fd, STDERR_FILENO);
        if (fd > STDERR_FILENO) {
            close(fd);
        }
    }
    return 0;
}

#endif
