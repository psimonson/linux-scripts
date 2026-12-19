/*
 * TWIDS - wire protocol implementation.
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#include "twids/protocol.h"
#include "twids/ipc.h"

#include <stdlib.h>
#include <string.h>

static void put_u16(unsigned char *p, unsigned int v)
{
    p[0] = (unsigned char)((v >> 8) & 0xff);
    p[1] = (unsigned char)(v & 0xff);
}

static void put_u32(unsigned char *p, twids_u32 v)
{
    p[0] = (unsigned char)((v >> 24) & 0xff);
    p[1] = (unsigned char)((v >> 16) & 0xff);
    p[2] = (unsigned char)((v >> 8) & 0xff);
    p[3] = (unsigned char)(v & 0xff);
}

static unsigned int get_u16(const unsigned char *p)
{
    return ((unsigned int)p[0] << 8) | (unsigned int)p[1];
}

static twids_u32 get_u32(const unsigned char *p)
{
    return ((twids_u32)p[0] << 24) | ((twids_u32)p[1] << 16) |
           ((twids_u32)p[2] << 8) | (twids_u32)p[3];
}

void twids_frame_init(struct twids_frame *f)
{
    f->type = 0;
    f->flags = 0;
    f->seq = 0;
    f->length = 0;
    f->payload = NULL;
}

void twids_frame_free(struct twids_frame *f)
{
    if (f == NULL) {
        return;
    }
    free(f->payload);
    f->payload = NULL;
    f->length = 0;
}

int twids_frame_encode(const struct twids_frame *f,
                       unsigned char hdr[TWIDS_PROTO_HEADER_LEN])
{
    if (f->length > TWIDS_MAX_PAYLOAD) {
        return -1;
    }
    hdr[0] = TWIDS_PROTO_MAGIC0;
    hdr[1] = TWIDS_PROTO_MAGIC1;
    hdr[2] = TWIDS_PROTO_MAGIC2;
    hdr[3] = TWIDS_PROTO_MAGIC3;
    hdr[4] = TWIDS_PROTO_VERSION;
    hdr[5] = f->type;
    put_u16(hdr + 6, f->flags);
    put_u32(hdr + 8, f->seq);
    put_u32(hdr + 12, f->length);
    return 0;
}

int twids_frame_decode(const unsigned char hdr[TWIDS_PROTO_HEADER_LEN],
                       struct twids_frame *f, char *err, size_t errlen)
{
    if (hdr[0] != TWIDS_PROTO_MAGIC0 || hdr[1] != TWIDS_PROTO_MAGIC1 ||
        hdr[2] != TWIDS_PROTO_MAGIC2 || hdr[3] != TWIDS_PROTO_MAGIC3) {
        twids_strlcpy(err, "bad protocol magic", errlen);
        return -1;
    }
    if (hdr[4] != TWIDS_PROTO_VERSION) {
        twids_snprintf(err, errlen, "unsupported protocol version %u",
                       (unsigned int)hdr[4]);
        return -1;
    }
    f->type = hdr[5];
    f->flags = (unsigned short)get_u16(hdr + 6);
    f->seq = get_u32(hdr + 8);
    f->length = get_u32(hdr + 12);
    if (f->length > TWIDS_MAX_PAYLOAD) {
        twids_strlcpy(err, "payload too large", errlen);
        return -1;
    }
    f->payload = NULL;
    return 0;
}

static int read_exact(struct twids_conn *c, void *buf, size_t len,
                      int timeout_ms)
{
    unsigned char *p = (unsigned char *)buf;
    size_t got = 0;
    unsigned long deadline = 0;
    int has_deadline = timeout_ms >= 0;

    if (has_deadline) {
        deadline = twids_now_ms() + (unsigned long)timeout_ms;
    }
    while (got < len) {
        int tmo = -1;
        int n;
        if (has_deadline) {
            unsigned long now = twids_now_ms();
            if (now >= deadline) {
                return -1;
            }
            tmo = (int)(deadline - now);
        }
        n = twids_conn_read(c, p + got, len - got, tmo);
        if (n <= 0) {
            return -1;
        }
        got += (size_t)n;
    }
    return 0;
}

static int write_all(struct twids_conn *c, const void *buf, size_t len,
                     int timeout_ms)
{
    const unsigned char *p = (const unsigned char *)buf;
    size_t sent = 0;
    unsigned long deadline = 0;
    int has_deadline = timeout_ms >= 0;

    if (has_deadline) {
        deadline = twids_now_ms() + (unsigned long)timeout_ms;
    }
    while (sent < len) {
        int tmo = -1;
        int n;
        if (has_deadline) {
            unsigned long now = twids_now_ms();
            if (now >= deadline) {
                return -1;
            }
            tmo = (int)(deadline - now);
        }
        n = twids_conn_write(c, p + sent, len - sent, tmo);
        if (n <= 0) {
            return -1;
        }
        sent += (size_t)n;
    }
    return 0;
}

int twids_frame_write(struct twids_conn *c, const struct twids_frame *f,
                      int timeout_ms)
{
    unsigned char hdr[TWIDS_PROTO_HEADER_LEN];

    if (twids_frame_encode(f, hdr) != 0) {
        return -1;
    }
    if (write_all(c, hdr, sizeof(hdr), timeout_ms) != 0) {
        return -1;
    }
    if (f->length > 0 &&
        write_all(c, f->payload, f->length, timeout_ms) != 0) {
        return -1;
    }
    return 0;
}

int twids_frame_read(struct twids_conn *c, struct twids_frame *f,
                     int timeout_ms)
{
    unsigned char hdr[TWIDS_PROTO_HEADER_LEN];
    char err[128];

    twids_frame_init(f);
    if (read_exact(c, hdr, sizeof(hdr), timeout_ms) != 0) {
        return -1;
    }
    if (twids_frame_decode(hdr, f, err, sizeof(err)) != 0) {
        return -1;
    }
    if (f->length > 0) {
        f->payload = (char *)malloc((size_t)f->length + 1);
        if (f->payload == NULL) {
            return -1;
        }
        if (read_exact(c, f->payload, f->length, timeout_ms) != 0) {
            twids_frame_free(f);
            return -1;
        }
        f->payload[f->length] = '\0';
    } else {
        f->payload = (char *)malloc(1);
        if (f->payload == NULL) {
            return -1;
        }
        f->payload[0] = '\0';
    }
    return 0;
}

int twids_tokens_split(char *payload, size_t len, char **tokens, int max)
{
    size_t i = 0;
    int n = 0;

    if (max <= 0) {
        return 0;
    }
    while (i < len && n < max) {
        tokens[n++] = payload + i;
        while (i < len && payload[i] != '\0') {
            i++;
        }
        if (i < len) {
            payload[i] = '\0';
            i++;
            if (i >= len) {
                break;
            }
        }
    }
    return n;
}

char *twids_tokens_join(char *const *tokens, int count, size_t *len_out)
{
    size_t total = 0;
    int i;
    char *buf;
    size_t off = 0;

    for (i = 0; i < count; i++) {
        total += strlen(tokens[i]) + 1;
    }
    if (total == 0) {
        total = 1;
    }
    buf = (char *)malloc(total);
    if (buf == NULL) {
        return NULL;
    }
    for (i = 0; i < count; i++) {
        size_t n = strlen(tokens[i]) + 1;
        memcpy(buf + off, tokens[i], n);
        off += n;
    }
    if (off == 0) {
        buf[0] = '\0';
        off = 1;
    }
    if (len_out != NULL) {
        *len_out = off;
    }
    return buf;
}

int twids_kv_append(struct twids_buf *b, const char *key, const char *value)
{
    return twids_buf_append_kv(b, key, "%s", value != NULL ? value : "");
}

static int kv_unescape(const char *src, char *out, size_t outlen)
{
    size_t o = 0;

    while (*src != '\0') {
        char c = *src++;
        if (c == '\\' && *src != '\0') {
            char e = *src++;
            switch (e) {
            case 'n': c = '\n'; break;
            case 'r': c = '\r'; break;
            case 't': c = '\t'; break;
            case '\\': c = '\\'; break;
            default: c = e; break;
            }
        }
        if (o + 1 < outlen) {
            out[o++] = c;
        }
    }
    if (outlen > 0) {
        out[o] = '\0';
    }
    return 0;
}

int twids_kv_get(const char *payload, const char *key, char *out, size_t outlen)
{
    const char *p = payload;
    size_t klen = strlen(key);

    if (outlen > 0) {
        out[0] = '\0';
    }
    if (payload == NULL) {
        return -1;
    }
    while (*p != '\0') {
        const char *end = strchr(p, '\n');
        size_t linelen = end != NULL ? (size_t)(end - p) : strlen(p);
        const char *eq = (const char *)memchr(p, '=', linelen);
        if (eq != NULL && (size_t)(eq - p) == klen &&
            memcmp(p, key, klen) == 0) {
            char tmp[1024];
            size_t vlen = linelen - klen - 1;
            if (vlen >= sizeof(tmp)) {
                vlen = sizeof(tmp) - 1;
            }
            memcpy(tmp, eq + 1, vlen);
            tmp[vlen] = '\0';
            kv_unescape(tmp, out, outlen);
            return 0;
        }
        if (end == NULL) {
            break;
        }
        p = end + 1;
    }
    return -1;
}

const char *twids_status_name(int status)
{
    switch (status) {
    case TWIDS_OK:       return "ok";
    case TWIDS_ERR:      return "error";
    case TWIDS_DENIED:   return "denied";
    case TWIDS_BADREQ:   return "bad-request";
    case TWIDS_NOTFOUND: return "not-found";
    default:             return "unknown";
    }
}

const char *twids_frame_type_name(int type)
{
    switch (type) {
    case TWIDS_FRAME_HELLO:    return "hello";
    case TWIDS_FRAME_WELCOME:  return "welcome";
    case TWIDS_FRAME_REQUEST:  return "request";
    case TWIDS_FRAME_RESPONSE: return "response";
    case TWIDS_FRAME_EVENT:    return "event";
    case TWIDS_FRAME_BYE:      return "bye";
    default:                   return "?";
    }
}
