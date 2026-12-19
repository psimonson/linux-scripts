/*
 * TWIDS - growable buffer.
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#include "twids/buf.h"

#include <stdlib.h>
#include <string.h>

void twids_buf_init(struct twids_buf *b)
{
    b->data = NULL;
    b->len = 0;
    b->cap = 0;
}

void twids_buf_free(struct twids_buf *b)
{
    if (b == NULL) {
        return;
    }
    free(b->data);
    b->data = NULL;
    b->len = 0;
    b->cap = 0;
}

void twids_buf_reset(struct twids_buf *b)
{
    b->len = 0;
    if (b->data != NULL && b->cap > 0) {
        b->data[0] = '\0';
    }
}

int twids_buf_reserve(struct twids_buf *b, size_t extra)
{
    size_t need;
    size_t cap;
    char *p;

    if (extra > (size_t)-1 - b->len - 1) {
        return -1;
    }
    need = b->len + extra + 1;
    if (need <= b->cap) {
        return 0;
    }
    cap = b->cap > 0 ? b->cap : 128;
    while (cap < need) {
        if (cap > (size_t)-1 / 2) {
            cap = need;
            break;
        }
        cap *= 2;
    }
    p = (char *)realloc(b->data, cap);
    if (p == NULL) {
        return -1;
    }
    b->data = p;
    b->cap = cap;
    if (b->len == 0) {
        b->data[0] = '\0';
    }
    return 0;
}

int twids_buf_appendn(struct twids_buf *b, const char *s, size_t n)
{
    if (n == 0) {
        return 0;
    }
    if (twids_buf_reserve(b, n) != 0) {
        return -1;
    }
    memcpy(b->data + b->len, s, n);
    b->len += n;
    b->data[b->len] = '\0';
    return 0;
}

int twids_buf_append(struct twids_buf *b, const char *s)
{
    if (s == NULL) {
        return 0;
    }
    return twids_buf_appendn(b, s, strlen(s));
}

int twids_buf_appendf(struct twids_buf *b, const char *fmt, ...)
{
    char stack[1024];
    char *heap;
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = twids_vsnprintf(stack, sizeof(stack), fmt, ap);
    va_end(ap);
    if (n < 0) {
        return -1;
    }
    if ((size_t)n < sizeof(stack)) {
        return twids_buf_appendn(b, stack, (size_t)n);
    }
    heap = (char *)malloc((size_t)n + 1);
    if (heap == NULL) {
        return -1;
    }
    va_start(ap, fmt);
    n = twids_vsnprintf(heap, (size_t)n + 1, fmt, ap);
    va_end(ap);
    if (n < 0) {
        free(heap);
        return -1;
    }
    n = twids_buf_appendn(b, heap, (size_t)n);
    free(heap);
    return n;
}

int twids_buf_append_kv(struct twids_buf *b, const char *key,
                        const char *fmt, ...)
{
    char stack[768];
    char *heap;
    va_list ap;
    int n;
    const char *p;

    va_start(ap, fmt);
    n = twids_vsnprintf(stack, sizeof(stack), fmt, ap);
    va_end(ap);
    if (n < 0) {
        return -1;
    }
    if ((size_t)n >= sizeof(stack)) {
        heap = (char *)malloc((size_t)n + 1);
        if (heap == NULL) {
            return -1;
        }
        va_start(ap, fmt);
        n = twids_vsnprintf(heap, (size_t)n + 1, fmt, ap);
        va_end(ap);
        if (n < 0) {
            free(heap);
            return -1;
        }
        p = heap;
    } else {
        heap = NULL;
        p = stack;
    }

    if (twids_buf_append(b, key) != 0 || twids_buf_append(b, "=") != 0) {
        free(heap);
        return -1;
    }
    while (*p != '\0') {
        char esc[3];
        switch (*p) {
        case '\\': twids_buf_append(b, "\\\\"); break;
        case '\n': twids_buf_append(b, "\\n"); break;
        case '\r': twids_buf_append(b, "\\r"); break;
        case '\t': twids_buf_append(b, "\\t"); break;
        default:
            esc[0] = *p;
            esc[1] = '\0';
            twids_buf_append(b, esc);
            break;
        }
        p++;
    }
    free(heap);
    return twids_buf_append(b, "\n");
}

const char *twids_buf_cstr(const struct twids_buf *b)
{
    if (b == NULL || b->data == NULL) {
        return "";
    }
    return b->data;
}
