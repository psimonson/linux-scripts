/*
 * TWIDS - configuration file handling.
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#include "twids/config.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void twids_config_defaults(struct twids_config *c)
{
    memset(c, 0, sizeof(*c));
    twids_strlcpy(c->socket_path, TWIDS_DEFAULT_SOCKET,
                  sizeof(c->socket_path));
#if defined(__ANDROID__)
    twids_strlcpy(c->pidfile, "/data/local/tmp/twidsd.pid",
                  sizeof(c->pidfile));
#else
    twids_strlcpy(c->pidfile, "/run/twids/twidsd.pid", sizeof(c->pidfile));
#endif
    c->logfile[0] = '\0';
    twids_strlcpy(c->log_level, "info", sizeof(c->log_level));
    twids_strlcpy(c->mode, "monitor", sizeof(c->mode));

    c->foreground = 0;
    c->enforce = 0;
    c->auto_drop = 1;
    c->interval_ms = 2000;
    c->drop_grace_ms = 0;
    c->max_conns = 512;
    c->history = 512;
    c->watch_exec = 1;
    c->watch_gui = 1;
    c->watch_conns = 1;
    c->hook_self = 0;

    twids_strlcpy(c->allow_cidrs, "127.0.0.0/8,::1/128",
                  sizeof(c->allow_cidrs));
    twids_strlcpy(c->protect_ports, "22,23,3389,5900-5910,5037,5555",
                  sizeof(c->protect_ports));
    c->drop_ports[0] = '\0';
    c->allow_exec[0] = '\0';
    c->deny_exec[0] = '\0';
    twids_strlcpy(c->hook_library, TWIDS_HOOK_LIB, sizeof(c->hook_library));
    twids_strlcpy(c->config_path, TWIDS_DEFAULT_CONFIG, sizeof(c->config_path));
}

static int set_string(char *dst, size_t dstlen, const char *value)
{
    if (strlen(value) >= dstlen) {
        return -1;
    }
    twids_strlcpy(dst, value, dstlen);
    return 0;
}

int twids_config_set(struct twids_config *c, const char *key,
                     const char *value, char *err, size_t errlen)
{
    long n;

    if (strcmp(key, "socket") == 0 || strcmp(key, "socket_path") == 0) {
        if (set_string(c->socket_path, sizeof(c->socket_path), value) != 0) {
            goto toolong;
        }
    } else if (strcmp(key, "pidfile") == 0) {
        if (set_string(c->pidfile, sizeof(c->pidfile), value) != 0) {
            goto toolong;
        }
    } else if (strcmp(key, "logfile") == 0) {
        if (set_string(c->logfile, sizeof(c->logfile), value) != 0) {
            goto toolong;
        }
    } else if (strcmp(key, "log_level") == 0) {
        if (set_string(c->log_level, sizeof(c->log_level), value) != 0) {
            goto toolong;
        }
    } else if (strcmp(key, "mode") == 0) {
        if (strcmp(value, "monitor") != 0 && strcmp(value, "enforce") != 0) {
            twids_strlcpy(err, "mode must be 'monitor' or 'enforce'", errlen);
            return -1;
        }
        twids_strlcpy(c->mode, value, sizeof(c->mode));
        c->enforce = strcmp(value, "enforce") == 0;
    } else if (strcmp(key, "foreground") == 0) {
        c->foreground = twids_parse_bool(value);
    } else if (strcmp(key, "auto_drop") == 0) {
        c->auto_drop = twids_parse_bool(value);
    } else if (strcmp(key, "interval_ms") == 0) {
        if (twids_parse_long(value, &n) != 0 || n < 100 || n > 3600000) {
            twids_strlcpy(err, "interval_ms out of range (100..3600000)",
                          errlen);
            return -1;
        }
        c->interval_ms = (int)n;
    } else if (strcmp(key, "drop_grace_ms") == 0) {
        if (twids_parse_long(value, &n) != 0 || n < 0 || n > 600000) {
            twids_strlcpy(err, "drop_grace_ms out of range", errlen);
            return -1;
        }
        c->drop_grace_ms = (int)n;
    } else if (strcmp(key, "max_conns") == 0) {
        if (twids_parse_long(value, &n) != 0 || n < 16 || n > 65536) {
            twids_strlcpy(err, "max_conns out of range (16..65536)", errlen);
            return -1;
        }
        c->max_conns = (int)n;
    } else if (strcmp(key, "history") == 0) {
        if (twids_parse_long(value, &n) != 0 || n < 16 || n > 65536) {
            twids_strlcpy(err, "history out of range (16..65536)", errlen);
            return -1;
        }
        c->history = (int)n;
    } else if (strcmp(key, "watch_exec") == 0) {
        c->watch_exec = twids_parse_bool(value);
    } else if (strcmp(key, "watch_gui") == 0) {
        c->watch_gui = twids_parse_bool(value);
    } else if (strcmp(key, "watch_conns") == 0) {
        c->watch_conns = twids_parse_bool(value);
    } else if (strcmp(key, "hook_self") == 0) {
        c->hook_self = twids_parse_bool(value);
    } else if (strcmp(key, "allow_cidrs") == 0) {
        if (set_string(c->allow_cidrs, sizeof(c->allow_cidrs), value) != 0) {
            goto toolong;
        }
    } else if (strcmp(key, "protect_ports") == 0) {
        if (set_string(c->protect_ports, sizeof(c->protect_ports), value) != 0) {
            goto toolong;
        }
    } else if (strcmp(key, "drop_ports") == 0) {
        if (set_string(c->drop_ports, sizeof(c->drop_ports), value) != 0) {
            goto toolong;
        }
    } else if (strcmp(key, "allow_exec") == 0) {
        if (set_string(c->allow_exec, sizeof(c->allow_exec), value) != 0) {
            goto toolong;
        }
    } else if (strcmp(key, "deny_exec") == 0) {
        if (set_string(c->deny_exec, sizeof(c->deny_exec), value) != 0) {
            goto toolong;
        }
    } else if (strcmp(key, "hook_library") == 0) {
        if (set_string(c->hook_library, sizeof(c->hook_library), value) != 0) {
            goto toolong;
        }
    } else if (strcmp(key, "config_path") == 0) {
        if (set_string(c->config_path, sizeof(c->config_path), value) != 0) {
            goto toolong;
        }
    } else {
        twids_snprintf(err, errlen, "unknown configuration key '%s'", key);
        return -1;
    }
    return 0;

toolong:
    twids_snprintf(err, errlen, "value for '%s' is too long", key);
    return -1;
}

int twids_config_load(struct twids_config *c, const char *path,
                      char *err, size_t errlen)
{
    FILE *fp;
    char line[1024];
    int lineno = 0;
    int rc = 0;

    if (path == NULL || path[0] == '\0') {
        path = TWIDS_DEFAULT_CONFIG;
    }
    fp = fopen(path, "r");
    if (fp == NULL) {
        if (errno == ENOENT) {
            twids_strlcpy(c->config_path, path, sizeof(c->config_path));
            return 0;
        }
        twids_snprintf(err, errlen, "cannot open %s: %s", path,
                       strerror(errno));
        return -1;
    }
    twids_strlcpy(c->config_path, path, sizeof(c->config_path));
    while (fgets(line, (int)sizeof(line), fp) != NULL) {
        char *s;
        char *eq;
        lineno++;
        s = twids_trim(line);
        if (*s == '\0' || *s == '#' || *s == ';' || *s == '[') {
            continue;
        }
        eq = strchr(s, '=');
        if (eq == NULL) {
            twids_snprintf(err, errlen, "%s:%d: expected key = value",
                           path, lineno);
            rc = -1;
            break;
        }
        *eq = '\0';
        if (twids_config_set(c, twids_trim(s), twids_trim(eq + 1),
                             err, errlen) != 0) {
            char tmp[256];
            twids_strlcpy(tmp, err, sizeof(tmp));
            twids_snprintf(err, errlen, "%s:%d: %s", path, lineno, tmp);
            rc = -1;
            break;
        }
    }
    fclose(fp);
    return rc;
}

void twids_config_format(const struct twids_config *c, struct twids_buf *out)
{
    twids_buf_append_kv(out, "socket", "%s", c->socket_path);
    twids_buf_append_kv(out, "pidfile", "%s", c->pidfile);
    twids_buf_append_kv(out, "logfile", "%s", c->logfile);
    twids_buf_append_kv(out, "log_level", "%s", c->log_level);
    twids_buf_append_kv(out, "mode", "%s", c->mode);
    twids_buf_append_kv(out, "foreground", "%d", c->foreground);
    twids_buf_append_kv(out, "auto_drop", "%d", c->auto_drop);
    twids_buf_append_kv(out, "interval_ms", "%d", c->interval_ms);
    twids_buf_append_kv(out, "drop_grace_ms", "%d", c->drop_grace_ms);
    twids_buf_append_kv(out, "max_conns", "%d", c->max_conns);
    twids_buf_append_kv(out, "history", "%d", c->history);
    twids_buf_append_kv(out, "watch_exec", "%d", c->watch_exec);
    twids_buf_append_kv(out, "watch_gui", "%d", c->watch_gui);
    twids_buf_append_kv(out, "watch_conns", "%d", c->watch_conns);
    twids_buf_append_kv(out, "hook_self", "%d", c->hook_self);
    twids_buf_append_kv(out, "allow_cidrs", "%s", c->allow_cidrs);
    twids_buf_append_kv(out, "protect_ports", "%s", c->protect_ports);
    twids_buf_append_kv(out, "drop_ports", "%s", c->drop_ports);
    twids_buf_append_kv(out, "allow_exec", "%s", c->allow_exec);
    twids_buf_append_kv(out, "deny_exec", "%s", c->deny_exec);
    twids_buf_append_kv(out, "hook_library", "%s", c->hook_library);
    twids_buf_append_kv(out, "config_path", "%s", c->config_path);
}

int twids_config_save(const struct twids_config *c, const char *path,
                      char *err, size_t errlen)
{
    struct twids_buf b;
    struct twids_config copy;
    FILE *fp;
    int rc = 0;

    if (path == NULL || path[0] == '\0') {
        path = c->config_path;
    }
    copy = *c;
    twids_strlcpy(copy.config_path, path, sizeof(copy.config_path));
    twids_buf_init(&b);
    twids_buf_append(&b, "# TWIDS configuration - written by twidsctl\n");
    twids_config_format(&copy, &b);
    fp = fopen(path, "w");
    if (fp == NULL) {
        twids_snprintf(err, errlen, "cannot write %s: %s", path,
                       strerror(errno));
        twids_buf_free(&b);
        return -1;
    }
    if (b.len > 0 && fwrite(b.data, 1, b.len, fp) != b.len) {
        twids_snprintf(err, errlen, "short write to %s", path);
        rc = -1;
    }
    if (fclose(fp) != 0 && rc == 0) {
        twids_snprintf(err, errlen, "cannot close %s", path);
        rc = -1;
    }
    twids_buf_free(&b);
    return rc;
}
