/*
 * TWIDS - daemon configuration.
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#ifndef TWIDS_CONFIG_H
#define TWIDS_CONFIG_H

#include "twids/platform.h"
#include "twids/buf.h"

struct twids_config {
    char socket_path[TWIDS_PATH_MAX];
    char pidfile[TWIDS_PATH_MAX];
    char logfile[TWIDS_PATH_MAX];
    char log_level[16];
    char mode[16];                  /* "monitor" or "enforce" */

    int  foreground;
    int  enforce;
    int  auto_drop;
    int  interval_ms;
    int  drop_grace_ms;
    int  max_conns;
    int  history;
    int  watch_exec;
    int  watch_gui;
    int  watch_conns;
    int  hook_self;

    char allow_cidrs[1024];
    char protect_ports[256];
    char drop_ports[256];
    char allow_exec[1024];
    char deny_exec[1024];
    char hook_library[TWIDS_PATH_MAX];

    char config_path[TWIDS_PATH_MAX];
};

void twids_config_defaults(struct twids_config *c);
int  twids_config_load(struct twids_config *c, const char *path,
                       char *err, size_t errlen);
int  twids_config_set(struct twids_config *c, const char *key,
                      const char *value, char *err, size_t errlen);
void twids_config_format(const struct twids_config *c, struct twids_buf *out);
int  twids_config_save(const struct twids_config *c, const char *path,
                       char *err, size_t errlen);

#endif /* TWIDS_CONFIG_H */
