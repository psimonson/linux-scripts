/*
 * TWIDS - daemon entry points (also used by the Android JNI bridge).
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#ifndef TWIDS_DAEMON_H
#define TWIDS_DAEMON_H

#include "twids/platform.h"

const char *twids_version(void);

/* Full command line entry point.  Daemonizes unless -f is present. */
int twidsd_main(int argc, char **argv);

/* Run in the calling thread, never daemonize.  Returns 0 on clean shutdown. */
int twidsd_run_embedded(const char *config_path, const char *socket_path,
                        const char *logfile);

/* Ask a running daemon (in this process) to stop. */
void twidsd_request_stop(void);
int  twidsd_is_running(void);

#endif /* TWIDS_DAEMON_H */
