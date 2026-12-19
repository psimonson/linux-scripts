/*
 * TWIDS - client side IPC convenience API.
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#ifndef TWIDS_CLIENT_H
#define TWIDS_CLIENT_H

#include "twids/platform.h"
#include "twids/protocol.h"

typedef struct twids_client {
    struct twids_conn *conn;
    twids_u32 seq;
} twids_client_t;

int  twids_client_open(twids_client_t *cl, const char *path, int timeout_ms,
                       char *err, size_t errlen);
void twids_client_close(twids_client_t *cl);
int  twids_client_request(twids_client_t *cl, int argc, char **argv,
                          struct twids_frame *resp, int timeout_ms,
                          char *err, size_t errlen);
int  twids_client_simple(const char *path, int argc, char **argv,
                         struct twids_frame *resp, int timeout_ms,
                         char *err, size_t errlen);
int  twids_client_event(const char *path, const char *kv_payload,
                        int timeout_ms);

#endif /* TWIDS_CLIENT_H */
