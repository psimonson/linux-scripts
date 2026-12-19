/*
 * TWIDS - logging.
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#ifndef TWIDS_LOG_H
#define TWIDS_LOG_H

#include "twids/platform.h"

enum twids_log_level {
    TWIDS_LOG_ERROR = 0,
    TWIDS_LOG_WARN  = 1,
    TWIDS_LOG_INFO  = 2,
    TWIDS_LOG_DEBUG = 3
};

int  twids_log_init(const char *path, int level);
void twids_log_shutdown(void);
void twids_log_set_level(int level);
int  twids_log_level_from_name(const char *name);
const char *twids_log_level_name(int level);
void twids_log(int level, const char *fmt, ...);

#endif /* TWIDS_LOG_H */
