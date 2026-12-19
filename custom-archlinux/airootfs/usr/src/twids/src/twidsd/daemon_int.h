/*
 * TWIDS - internal daemon declarations.
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#ifndef TWIDS_DAEMON_INT_H
#define TWIDS_DAEMON_INT_H

#include "twids.h"
#include "twids/ipc.h"

struct twids_daemon {
    struct twids_config cfg;
    struct twids_policy policy;
    struct twids_eventlog events;
    struct twids_conntable conns;
    twids_listener_t *listener;
    volatile int running;
    twids_mutex_t lock;
    int client_count;
    unsigned long started_ms;
    unsigned long started_sec;
    unsigned long stat_requests;
    unsigned long stat_hook_events;
    unsigned long stat_execs;
    unsigned long stat_execs_denied;
    unsigned long stat_gui;
    unsigned long stat_forks;
    unsigned long stat_exits;
    unsigned long stat_conns_denied;
    unsigned long stat_conns_dropped;
    unsigned long stat_errors;
};

int  twidsd_dispatch(struct twids_daemon *d, int argc, char **argv,
                     struct twids_buf *out, int *stop_after);
void twidsd_handle_hook_event(struct twids_daemon *d, const char *payload);
void twidsd_watch_loop(struct twids_daemon *d);
void *twidsd_watch_entry(void *arg);
int  twidsd_launch(struct twids_daemon *d, int argc, char **argv,
                   struct twids_buf *out, char *err, size_t errlen);
int  twidsd_serve(struct twids_config *cfg, int write_pid);
int  twidsd_write_pidfile(const char *path, char *err, size_t errlen);
void twidsd_remove_pidfile(const char *path);
int  twidsd_daemonize(const char *pidfile, char *err, size_t errlen);
void twidsd_install_signal_handlers(void);
int  twidsd_stop_requested(void);
void twidsd_reset_stop(void);

#ifdef TWIDS_OS_WINDOWS
int twids_win_service_dispatch(void);
int twids_win_service_install(void);
int twids_win_service_remove(void);
#endif

#endif /* TWIDS_DAEMON_INT_H */
