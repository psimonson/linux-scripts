/*
 * TWIDS - small C89 utility routines.
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#include "twids/platform.h"

#include <ctype.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

size_t twids_strlcpy(char *dst, const char *src, size_t size)
{
    size_t n;

    if (size == 0) {
        return strlen(src);
    }
    n = strlen(src);
    if (n >= size) {
        n = size - 1;
    }
    memcpy(dst, src, n);
    dst[n] = '\0';
    return strlen(src);
}

size_t twids_strlcat(char *dst, const char *src, size_t size)
{
    size_t dlen;
    size_t slen;

    dlen = strlen(dst);
    slen = strlen(src);
    if (dlen >= size) {
        return size + slen;
    }
    if (slen >= size - dlen) {
        slen = size - dlen - 1;
    }
    memcpy(dst + dlen, src, slen);
    dst[dlen + slen] = '\0';
    return dlen + strlen(src);
}

char *twids_strdup(const char *s)
{
    size_t n;
    char *p;

    if (s == NULL) {
        return NULL;
    }
    n = strlen(s) + 1;
    p = (char *)malloc(n);
    if (p != NULL) {
        memcpy(p, s, n);
    }
    return p;
}

char *twids_trim(char *s)
{
    char *end;

    if (s == NULL) {
        return NULL;
    }
    while (*s != '\0' && isspace((unsigned char)*s)) {
        s++;
    }
    end = s + strlen(s);
    while (end > s && isspace((unsigned char)end[-1])) {
        end--;
    }
    *end = '\0';
    return s;
}

void twids_sanitize(char *s)
{
    while (s != NULL && *s != '\0') {
        unsigned char c = (unsigned char)*s;
        if (c < 0x20 || c == 0x7f || c == '\n' || c == '\r' || c == '\t') {
            *s = ' ';
        }
        s++;
    }
}

int twids_parse_long(const char *s, long *out)
{
    char *end;
    long v;

    if (s == NULL || *s == '\0') {
        return -1;
    }
    errno = 0;
    v = strtol(s, &end, 0);
    if (errno != 0 || end == s) {
        return -1;
    }
    while (*end != '\0' && isspace((unsigned char)*end)) {
        end++;
    }
    if (*end != '\0') {
        return -1;
    }
    *out = v;
    return 0;
}

int twids_parse_bool(const char *s)
{
    if (s == NULL) {
        return 0;
    }
    if (strcmp(s, "1") == 0 || strcmp(s, "yes") == 0 ||
        strcmp(s, "true") == 0 || strcmp(s, "on") == 0) {
        return 1;
    }
    return 0;
}

static int twids_char_eq(int a, int b)
{
#ifdef _WIN32
    return tolower(a) == tolower(b);
#else
    return a == b;
#endif
}

int twids_glob_match(const char *pattern, const char *text)
{
    const char *star = NULL;
    const char *mark = NULL;

    if (pattern == NULL || text == NULL) {
        return 0;
    }
    while (*text != '\0') {
        if (*pattern == '*') {
            star = pattern++;
            mark = text;
        } else if (*pattern == '?' ||
                   (*pattern != '\0' && twids_char_eq(*pattern, *text))) {
            pattern++;
            text++;
        } else if (star != NULL) {
            pattern = star + 1;
            text = ++mark;
        } else {
            return 0;
        }
    }
    while (*pattern == '*') {
        pattern++;
    }
    return *pattern == '\0';
}
