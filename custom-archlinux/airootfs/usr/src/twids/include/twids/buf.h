/*
 * TWIDS - growable byte/string buffer.
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#ifndef TWIDS_BUF_H
#define TWIDS_BUF_H

#include "twids/platform.h"

struct twids_buf {
    char  *data;
    size_t len;
    size_t cap;
};

void twids_buf_init(struct twids_buf *b);
void twids_buf_free(struct twids_buf *b);
void twids_buf_reset(struct twids_buf *b);
int  twids_buf_reserve(struct twids_buf *b, size_t extra);
int  twids_buf_append(struct twids_buf *b, const char *s);
int  twids_buf_appendn(struct twids_buf *b, const char *s, size_t n);
int  twids_buf_appendf(struct twids_buf *b, const char *fmt, ...);
int  twids_buf_append_kv(struct twids_buf *b, const char *key, const char *fmt, ...);
const char *twids_buf_cstr(const struct twids_buf *b);

#endif /* TWIDS_BUF_H */
