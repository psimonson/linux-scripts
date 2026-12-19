/*
 * TWIDS - local IPC transport (Unix domain sockets / Windows named pipes).
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#ifndef TWIDS_IPC_H
#define TWIDS_IPC_H

#include "twids/platform.h"

typedef struct twids_conn twids_conn_t;
typedef struct twids_listener twids_listener_t;

twids_conn_t *twids_conn_connect(const char *path, int timeout_ms,
                                 char *err, size_t errlen);
void twids_conn_close(twids_conn_t *c);
int  twids_conn_read(twids_conn_t *c, void *buf, size_t len, int timeout_ms);
int  twids_conn_write(twids_conn_t *c, const void *buf, size_t len, int timeout_ms);
long twids_conn_peer_uid(twids_conn_t *c);
int  twids_conn_valid(const twids_conn_t *c);

twids_listener_t *twids_listener_open(const char *path, char *err, size_t errlen);
twids_conn_t *twids_listener_accept(twids_listener_t *l, int timeout_ms);
void twids_listener_close(twids_listener_t *l);
const char *twids_listener_path(const twids_listener_t *l);

#endif /* TWIDS_IPC_H */
