/*
 * TWIDS - IPC wire protocol.
 *
 * Every message is a 16 byte header followed by an optional payload:
 *
 *   offset  size  field
 *   0       4     magic  'T','W','I','D'
 *   4       1     protocol version
 *   5       1     frame type
 *   6       2     flags (response status / reserved), network order
 *   8       4     sequence number, network order
 *   12      4     payload length, network order (max 1 MiB)
 *
 * Request payloads are NUL separated tokens.  Event payloads are newline
 * separated "key=value" pairs with C-style escaping.  Response payloads are
 * free form UTF-8/ASCII text meant for humans and for twidsctl.
 *
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#ifndef TWIDS_PROTOCOL_H
#define TWIDS_PROTOCOL_H

#include "twids/platform.h"
#include "twids/buf.h"

#define TWIDS_PROTO_MAGIC0 'T'
#define TWIDS_PROTO_MAGIC1 'W'
#define TWIDS_PROTO_MAGIC2 'I'
#define TWIDS_PROTO_MAGIC3 'D'
#define TWIDS_PROTO_VERSION 1
#define TWIDS_PROTO_HEADER_LEN 16
#define TWIDS_MAX_PAYLOAD (1024 * 1024)
#define TWIDS_MAX_TOKENS 64

enum twids_frame_type {
    TWIDS_FRAME_HELLO    = 1,
    TWIDS_FRAME_WELCOME  = 2,
    TWIDS_FRAME_REQUEST  = 3,
    TWIDS_FRAME_RESPONSE = 4,
    TWIDS_FRAME_EVENT    = 5,
    TWIDS_FRAME_BYE      = 6
};

enum twids_status {
    TWIDS_OK        = 0,
    TWIDS_ERR       = 1,
    TWIDS_DENIED    = 2,
    TWIDS_BADREQ    = 3,
    TWIDS_NOTFOUND  = 4
};

struct twids_frame {
    unsigned char type;
    unsigned short flags;
    twids_u32 seq;
    twids_u32 length;
    char *payload;              /* NUL terminated, malloc'd */
};

void twids_frame_init(struct twids_frame *f);
void twids_frame_free(struct twids_frame *f);
int  twids_frame_encode(const struct twids_frame *f,
                        unsigned char hdr[TWIDS_PROTO_HEADER_LEN]);
int  twids_frame_decode(const unsigned char hdr[TWIDS_PROTO_HEADER_LEN],
                        struct twids_frame *f, char *err, size_t errlen);

struct twids_conn;
int twids_frame_write(struct twids_conn *c, const struct twids_frame *f,
                      int timeout_ms);
int twids_frame_read(struct twids_conn *c, struct twids_frame *f,
                     int timeout_ms);

int   twids_tokens_split(char *payload, size_t len, char **tokens, int max);
char *twids_tokens_join(char *const *tokens, int count, size_t *len_out);

int twids_kv_append(struct twids_buf *b, const char *key, const char *value);
int twids_kv_get(const char *payload, const char *key, char *out, size_t outlen);

const char *twids_status_name(int status);
const char *twids_frame_type_name(int type);

#endif /* TWIDS_PROTOCOL_H */
