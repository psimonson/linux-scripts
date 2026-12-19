/*
 * TWIDS - logging.
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#include "twids/log.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static FILE *g_log_fp = NULL;
static int g_log_owns_fp = 0;
static int g_log_level = TWIDS_LOG_INFO;
static twids_mutex_t g_log_lock;
static int g_log_lock_ready = 0;

int twids_log_level_from_name(const char *name)
{
    if (name == NULL) {
        return TWIDS_LOG_INFO;
    }
    if (strcmp(name, "error") == 0) {
        return TWIDS_LOG_ERROR;
    }
    if (strcmp(name, "warn") == 0 || strcmp(name, "warning") == 0) {
        return TWIDS_LOG_WARN;
    }
    if (strcmp(name, "info") == 0) {
        return TWIDS_LOG_INFO;
    }
    if (strcmp(name, "debug") == 0) {
        return TWIDS_LOG_DEBUG;
    }
    return TWIDS_LOG_INFO;
}

const char *twids_log_level_name(int level)
{
    switch (level) {
    case TWIDS_LOG_ERROR: return "error";
    case TWIDS_LOG_WARN:  return "warn";
    case TWIDS_LOG_INFO:  return "info";
    case TWIDS_LOG_DEBUG: return "debug";
    default:              return "?";
    }
}

int twids_log_init(const char *path, int level)
{
    if (!g_log_lock_ready) {
        if (twids_mutex_init(&g_log_lock) == 0) {
            g_log_lock_ready = 1;
        }
    }
    g_log_level = level;
    if (g_log_fp != NULL && g_log_owns_fp) {
        fclose(g_log_fp);
    }
    g_log_fp = NULL;
    g_log_owns_fp = 0;
    if (path != NULL && path[0] != '\0' &&
        strcmp(path, "-") != 0 && strcmp(path, "stderr") != 0) {
        g_log_fp = fopen(path, "a");
        if (g_log_fp == NULL) {
            g_log_fp = stderr;
            return -1;
        }
        g_log_owns_fp = 1;
    } else {
        g_log_fp = stderr;
    }
    return 0;
}

void twids_log_shutdown(void)
{
    if (g_log_fp != NULL && g_log_owns_fp) {
        fclose(g_log_fp);
    }
    g_log_fp = NULL;
    g_log_owns_fp = 0;
    if (g_log_lock_ready) {
        twids_mutex_destroy(&g_log_lock);
        g_log_lock_ready = 0;
    }
}

void twids_log_set_level(int level)
{
    g_log_level = level;
}

void twids_log(int level, const char *fmt, ...)
{
    char msg[1024];
    char stamp[64];
    time_t now;
    struct tm tmv;
    va_list ap;
    FILE *fp;

    if (level > g_log_level) {
        return;
    }
    va_start(ap, fmt);
    twids_vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);

    now = time(NULL);
#if defined(_WIN32)
    {
        struct tm *tmp = localtime(&now);
        if (tmp != NULL) {
            tmv = *tmp;
        } else {
            memset(&tmv, 0, sizeof(tmv));
        }
    }
#else
    if (localtime_r(&now, &tmv) == NULL) {
        memset(&tmv, 0, sizeof(tmv));
    }
#endif
    strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", &tmv);

    if (g_log_lock_ready) {
        twids_mutex_lock(&g_log_lock);
    }
    fp = g_log_fp != NULL ? g_log_fp : stderr;
    fprintf(fp, "[%s] [%-5s] [%ld] %s\n", stamp,
            twids_log_level_name(level), (long)twids_getpid(), msg);
    fflush(fp);
    if (g_log_lock_ready) {
        twids_mutex_unlock(&g_log_lock);
    }
}
