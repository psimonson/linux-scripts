/*
 * TWIDS - launch a supervised program with the GOT hook library preloaded.
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#include "daemon_int.h"

#ifndef TWIDS_OS_WINDOWS

#include <errno.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int twidsd_launch(struct twids_daemon *d, int argc, char **argv,
                  struct twids_buf *out, char *err, size_t errlen)
{
    char **cargv;
    pid_t pid;
    int i;

    if (argc < 2 || argv[1][0] == '\0') {
        twids_snprintf(err, errlen, "usage: launch <program> [args...]");
        return -1;
    }
    cargv = (char **)calloc((size_t)argc, sizeof(char *));
    if (cargv == NULL) {
        twids_snprintf(err, errlen, "out of memory");
        return -1;
    }
    for (i = 1; i < argc; i++) {
        cargv[i - 1] = argv[i];
    }
    cargv[argc - 1] = NULL;

    pid = fork();
    if (pid < 0) {
        twids_snprintf(err, errlen, "fork: %s", strerror(errno));
        free(cargv);
        return -1;
    }
    if (pid == 0) {
        const char *hook = d->cfg.hook_library;
        const char *old = getenv("LD_PRELOAD");
        char preload[1024];

        signal(SIGINT, SIG_DFL);
        signal(SIGTERM, SIG_DFL);
        signal(SIGHUP, SIG_DFL);
        signal(SIGPIPE, SIG_DFL);
        signal(SIGCHLD, SIG_DFL);

        if (hook != NULL && hook[0] != '\0' && access(hook, R_OK) == 0) {
            if (old != NULL && old[0] != '\0') {
                twids_snprintf(preload, sizeof(preload), "%s:%s", hook, old);
            } else {
                twids_strlcpy(preload, hook, sizeof(preload));
            }
            setenv("LD_PRELOAD", preload, 1);
            if (d->cfg.socket_path[0] != '\0') {
                setenv("TWIDS_SOCKET", d->cfg.socket_path, 1);
            }
        }
        execvp(cargv[0], cargv);
        _exit(127);
    }

    twids_buf_appendf(out, "pid=%ld\n", (long)pid);
    twids_eventlog_add(&d->events, TWIDS_EV_DAEMON, twids_getpid(), 0,
                       twids_getuid(), "twidsd", "event=launch pid=%ld path=%s",
                       (long)pid, argv[1]);
    twids_log(TWIDS_LOG_INFO, "launched pid %ld: %s (hook=%s)",
              (long)pid, argv[1], d->cfg.hook_library);
    free(cargv);
    return 0;
}

#endif
