/*
 * TWIDS - client convenience functions.
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#include "twids/client.h"
#include "twids.h"
#include "twids/ipc.h"
#include "twids/config.h"

#include <stdlib.h>
#include <string.h>

const char *twids_version(void)
{
    return TWIDS_VERSION_STRING;
}

int twids_client_open(twids_client_t *cl, const char *path, int timeout_ms,
                      char *err, size_t errlen)
{
    struct twids_frame hello;
    struct twids_frame welcome;
    struct twids_buf b;
    char comm[TWIDS_COMM_MAX];
    int rc = -1;

    memset(cl, 0, sizeof(*cl));
    if (path == NULL || path[0] == '\0') {
        path = TWIDS_DEFAULT_SOCKET;
    }
    cl->conn = twids_conn_connect(path, timeout_ms, err, errlen);
    if (cl->conn == NULL) {
        return -1;
    }
    twids_get_comm(twids_getpid(), comm, sizeof(comm));

    twids_buf_init(&b);
    twids_buf_append_kv(&b, "pid", "%ld", twids_getpid());
    twids_buf_append_kv(&b, "uid", "%ld", twids_getuid());
    twids_buf_append_kv(&b, "name", "twidsctl");
    twids_buf_append_kv(&b, "comm", "%s", comm);
    twids_buf_append_kv(&b, "version", "%s", TWIDS_VERSION_STRING);

    twids_frame_init(&hello);
    hello.type = TWIDS_FRAME_HELLO;
    hello.seq = ++cl->seq;
    hello.length = (twids_u32)b.len;
    hello.payload = b.data;
    if (twids_frame_write(cl->conn, &hello, timeout_ms) != 0) {
        twids_strlcpy(err, "failed to send HELLO", errlen);
        twids_buf_free(&b);
        twids_client_close(cl);
        return -1;
    }
    twids_buf_free(&b);

    if (twids_frame_read(cl->conn, &welcome, timeout_ms) != 0 ||
        welcome.type != TWIDS_FRAME_WELCOME) {
        twids_strlcpy(err, "daemon did not send WELCOME", errlen);
        twids_frame_free(&welcome);
        twids_client_close(cl);
        return -1;
    }
    if (welcome.flags != TWIDS_OK) {
        twids_strlcpy(err, welcome.payload != NULL ? welcome.payload :
                           "connection rejected", errlen);
        twids_frame_free(&welcome);
        twids_client_close(cl);
        return -1;
    }
    twids_frame_free(&welcome);
    rc = 0;
    return rc;
}

void twids_client_close(twids_client_t *cl)
{
    if (cl == NULL) {
        return;
    }
    if (cl->conn != NULL) {
        twids_conn_close(cl->conn);
        cl->conn = NULL;
    }
}

int twids_client_request(twids_client_t *cl, int argc, char **argv,
                         struct twids_frame *resp, int timeout_ms,
                         char *err, size_t errlen)
{
    struct twids_frame req;
    char *payload;
    size_t len = 0;
    int rc;

    if (cl == NULL || cl->conn == NULL) {
        twids_strlcpy(err, "not connected", errlen);
        return -1;
    }
    payload = twids_tokens_join(argv, argc, &len);
    if (payload == NULL) {
        twids_strlcpy(err, "out of memory", errlen);
        return -1;
    }
    twids_frame_init(&req);
    req.type = TWIDS_FRAME_REQUEST;
    req.seq = ++cl->seq;
    req.length = (twids_u32)len;
    req.payload = payload;
    rc = twids_frame_write(cl->conn, &req, timeout_ms);
    free(payload);
    if (rc != 0) {
        twids_strlcpy(err, "failed to send request", errlen);
        return -1;
    }
    twids_frame_init(resp);
    if (twids_frame_read(cl->conn, resp, timeout_ms) != 0) {
        twids_strlcpy(err, "failed to read response", errlen);
        return -1;
    }
    if (resp->type != TWIDS_FRAME_RESPONSE) {
        twids_strlcpy(err, "unexpected frame from daemon", errlen);
        twids_frame_free(resp);
        return -1;
    }
    return 0;
}

int twids_client_simple(const char *path, int argc, char **argv,
                        struct twids_frame *resp, int timeout_ms,
                        char *err, size_t errlen)
{
    twids_client_t cl;
    int rc;

    if (twids_client_open(&cl, path, timeout_ms, err, errlen) != 0) {
        return -1;
    }
    rc = twids_client_request(&cl, argc, argv, resp, timeout_ms, err, errlen);
    twids_client_close(&cl);
    return rc;
}

int twids_client_event(const char *path, const char *kv_payload,
                       int timeout_ms)
{
    struct twids_conn *conn;
    struct twids_frame f;
    char err[128];
    int rc;

    if (path == NULL || path[0] == '\0') {
        path = TWIDS_DEFAULT_SOCKET;
    }
    conn = twids_conn_connect(path, timeout_ms, err, sizeof(err));
    if (conn == NULL) {
        return -1;
    }
    twids_frame_init(&f);
    f.type = TWIDS_FRAME_EVENT;
    f.length = (twids_u32)strlen(kv_payload);
    f.payload = (char *)kv_payload;
    rc = twids_frame_write(conn, &f, timeout_ms);
    twids_conn_close(conn);
    return rc;
}
