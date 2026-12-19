/*
 * TWIDS - daemon request dispatcher and hook event ingestion.
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#include "daemon_int.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

static long parse_long_arg(const char *s, long def)
{
    long v;

    if (s == NULL || twids_parse_long(s, &v) != 0) {
        return def;
    }
    return v;
}

static void fmt_endpoints(const struct twids_conn_info *c,
                          char *local, size_t llen,
                          char *remote, size_t rlen)
{
    char la[TWIDS_ADDR_MAX];
    char ra[TWIDS_ADDR_MAX];

    twids_format_ip(c->family, c->laddr, la, sizeof(la));
    twids_format_ip(c->family, c->raddr, ra, sizeof(ra));
    if (c->family == 6) {
        twids_snprintf(local, llen, "[%s]:%u", la, (unsigned int)c->lport);
        twids_snprintf(remote, rlen, "[%s]:%u", ra, (unsigned int)c->rport);
    } else {
        twids_snprintf(local, llen, "%s:%u", la, (unsigned int)c->lport);
        twids_snprintf(remote, rlen, "%s:%u", ra, (unsigned int)c->rport);
    }
}

static int reply_err(struct twids_buf *out, int status, const char *text)
{
    twids_buf_append(out, text);
    if (text != NULL && text[0] != '\0') {
        size_t n = strlen(text);
        if (text[n - 1] != '\n') {
            twids_buf_append(out, "\n");
        }
    }
    return status;
}

/* ------------------------------------------------------------------ */
/* status / policy                                                    */
/* ------------------------------------------------------------------ */

static int cmd_status(struct twids_daemon *d, struct twids_buf *out)
{
    unsigned long now = twids_now_ms();
    unsigned long up = now >= d->started_ms ? (now - d->started_ms) / 1000UL : 0;
    int installed = twids_platform_hooks_installed(d->cfg.hook_library);

    twids_buf_append_kv(out, "daemon", "twidsd");
    twids_buf_append_kv(out, "version", "%s", twids_version());
    twids_buf_append_kv(out, "platform", "%s", twids_platform_name());
    twids_buf_append_kv(out, "hook_engine", "%s", twids_hook_engine_name());
    twids_buf_append_kv(out, "pid", "%ld", twids_getpid());
    twids_buf_append_kv(out, "uid", "%ld", twids_getuid());
    twids_buf_append_kv(out, "uptime_sec", "%lu", up);
    twids_buf_append_kv(out, "started_sec", "%lu", d->started_sec);
    twids_buf_append_kv(out, "mode", "%s", d->cfg.mode);
    twids_buf_append_kv(out, "enforce", "%d", d->cfg.enforce ? 1 : 0);
    twids_buf_append_kv(out, "auto_drop", "%d", d->cfg.auto_drop ? 1 : 0);
    twids_buf_append_kv(out, "socket", "%s", d->cfg.socket_path);
    twids_buf_append_kv(out, "config", "%s", d->cfg.config_path);
    twids_buf_append_kv(out, "watch_exec", "%d", d->cfg.watch_exec ? 1 : 0);
    twids_buf_append_kv(out, "watch_gui", "%d", d->cfg.watch_gui ? 1 : 0);
    twids_buf_append_kv(out, "watch_conns", "%d", d->cfg.watch_conns ? 1 : 0);
    twids_buf_append_kv(out, "interval_ms", "%d", d->cfg.interval_ms);
    twids_buf_append_kv(out, "hook_library", "%s", d->cfg.hook_library);
    twids_buf_append_kv(out, "hooks_installed", "%d", installed ? 1 : 0);
    twids_buf_append_kv(out, "events_buffered", "%d",
                        twids_eventlog_count(&d->events));
    twids_buf_append_kv(out, "connections_tracked", "%d",
                        twids_conntable_count(&d->conns));
    twids_mutex_lock(&d->lock);
    twids_buf_append_kv(out, "clients", "%d", d->client_count);
    twids_buf_append_kv(out, "requests", "%lu", d->stat_requests);
    twids_buf_append_kv(out, "hook_events", "%lu", d->stat_hook_events);
    twids_mutex_unlock(&d->lock);
    twids_buf_append_kv(out, "execs_seen", "%lu", d->stat_execs);
    twids_buf_append_kv(out, "execs_denied", "%lu", d->stat_execs_denied);
    twids_buf_append_kv(out, "gui_events", "%lu", d->stat_gui);
    twids_buf_append_kv(out, "forks", "%lu", d->stat_forks);
    twids_buf_append_kv(out, "exits", "%lu", d->stat_exits);
    twids_buf_append_kv(out, "conns_denied", "%lu", d->stat_conns_denied);
    twids_buf_append_kv(out, "conns_dropped", "%lu", d->stat_conns_dropped);
    twids_buf_append_kv(out, "errors", "%lu", d->stat_errors);
    twids_buf_append_kv(out, "policy_allow_cidrs", "%s", d->cfg.allow_cidrs);
    twids_buf_append_kv(out, "policy_protect_ports", "%s",
                        d->cfg.protect_ports);
    twids_buf_append_kv(out, "policy_drop_ports", "%s", d->cfg.drop_ports);
    twids_buf_append_kv(out, "policy_allow_exec", "%s", d->cfg.allow_exec);
    twids_buf_append_kv(out, "policy_deny_exec", "%s", d->cfg.deny_exec);
    return TWIDS_OK;
}

/* ------------------------------------------------------------------ */
/* events                                                             */
/* ------------------------------------------------------------------ */

static int cmd_events(struct twids_daemon *d, int argc, char **argv,
                      struct twids_buf *out, int since_mode)
{
    unsigned long since = 0;
    long max = 200;
    struct twids_event *evs;
    int n;
    int i;
    int idx = 1;

    if (since_mode) {
        if (argc < 2) {
            return reply_err(out, TWIDS_BADREQ,
                             "usage: events-since <seq> [max]");
        }
        since = (unsigned long)parse_long_arg(argv[1], 0);
        idx = 2;
    }
    if (argc > idx) {
        max = parse_long_arg(argv[idx], 200);
    }
    if (max < 1) {
        max = 1;
    }
    if (max > 4096) {
        max = 4096;
    }
    evs = (struct twids_event *)malloc((size_t)max * sizeof(*evs));
    if (evs == NULL) {
        return reply_err(out, TWIDS_ERR, "out of memory");
    }
    twids_buf_appendf(out, "next=%lu\n", twids_eventlog_cursor(&d->events));
    n = twids_eventlog_since(&d->events, since, evs, (int)max);
    for (i = 0; i < n; i++) {
        twids_eventlog_format(&evs[i], out);
    }
    free(evs);
    return TWIDS_OK;
}

/* ------------------------------------------------------------------ */
/* connections                                                        */
/* ------------------------------------------------------------------ */

static int cmd_conns(struct twids_daemon *d, struct twids_buf *out)
{
    int max = d->cfg.max_conns;
    struct twids_conn_info *snap;
    int n;
    int i;

    snap = (struct twids_conn_info *)malloc((size_t)max * sizeof(*snap));
    if (snap == NULL) {
        return reply_err(out, TWIDS_ERR, "out of memory");
    }
    n = twids_conntable_snapshot(&d->conns, snap, max);
    twids_buf_appendf(out, "connections=%d\n", n);
    for (i = 0; i < n; i++) {
        twids_conn_format(&snap[i], out, i == 0);
    }
    free(snap);
    return TWIDS_OK;
}

static int drop_one(struct twids_daemon *d, const struct twids_conn_info *c,
                    char *err, size_t errlen)
{
    char local[128];
    char remote[128];
    char reason[128];

    if (twids_platform_drop(c, err, errlen) != 0) {
        twids_mutex_lock(&d->lock);
        d->stat_errors++;
        twids_mutex_unlock(&d->lock);
        return -1;
    }
    fmt_endpoints(c, local, sizeof(local), remote, sizeof(remote));
    twids_conntable_set_verdict(&d->conns, c->id, TWIDS_VERDICT_DENY,
                                "dropped by daemon");
    twids_log(TWIDS_LOG_WARN, "dropped connection %s -> %s (pid %ld %s)",
              local, remote, c->pid, c->comm);
    twids_mutex_lock(&d->lock);
    d->stat_conns_dropped++;
    twids_mutex_unlock(&d->lock);
    twids_snprintf(reason, sizeof(reason), "local=%s remote=%s pid=%ld comm=%s",
                   local, remote, c->pid, c->comm);
    twids_eventlog_add(&d->events, TWIDS_EV_CONN_DROP, c->pid, 0, c->uid,
                       c->comm, "conn=%lu %s", c->id, reason);
    return 0;
}

static int cmd_drop(struct twids_daemon *d, int argc, char **argv,
                    struct twids_buf *out)
{
    char err[256];

    if (argc < 2) {
        return reply_err(out, TWIDS_BADREQ, "usage: drop <id|all>");
    }
    err[0] = '\0';
    if (strcmp(argv[1], "all") == 0) {
        int max = d->cfg.max_conns;
        struct twids_conn_info *snap;
        int n;
        int i;
        int dropped = 0;
        int failed = 0;
        char lasterr[256];

        lasterr[0] = '\0';
        snap = (struct twids_conn_info *)malloc((size_t)max * sizeof(*snap));
        if (snap == NULL) {
            return reply_err(out, TWIDS_ERR, "out of memory");
        }
        n = twids_conntable_snapshot(&d->conns, snap, max);
        for (i = 0; i < n; i++) {
            if (snap[i].verdict != TWIDS_VERDICT_DENY) {
                continue;
            }
            if (strncmp(snap[i].reason, "dropped", 7) == 0) {
                continue;
            }
            if (drop_one(d, &snap[i], err, sizeof(err)) == 0) {
                dropped++;
            } else {
                failed++;
                twids_strlcpy(lasterr, err, sizeof(lasterr));
            }
        }
        free(snap);
        twids_buf_appendf(out, "dropped=%d failed=%d\n", dropped, failed);
        if (failed > 0 && dropped == 0) {
            return reply_err(out, TWIDS_ERR, lasterr);
        }
        return TWIDS_OK;
    } else {
        long id = parse_long_arg(argv[1], -1);
        struct twids_conn_info c;

        if (id < 0) {
            return reply_err(out, TWIDS_BADREQ, "invalid connection id");
        }
        if (twids_conntable_find(&d->conns, (unsigned long)id, &c) != 0) {
            return reply_err(out, TWIDS_NOTFOUND, "no such connection");
        }
        if (drop_one(d, &c, err, sizeof(err)) != 0) {
            return reply_err(out, TWIDS_ERR, err);
        }
        twids_buf_appendf(out, "dropped=%ld conn=%ld\n", 1L, id);
        return TWIDS_OK;
    }
}

/* ------------------------------------------------------------------ */
/* hook event ingestion                                               */
/* ------------------------------------------------------------------ */

void twidsd_handle_hook_event(struct twids_daemon *d, const char *payload)
{
    char type[32];
    char comm[TWIDS_COMM_MAX];
    char detail[512];
    long pid;
    long ppid;
    long uid;
    int evtype;

    if (twids_kv_get(payload, "type", type, sizeof(type)) != 0) {
        return;
    }
    if (twids_kv_get(payload, "comm", comm, sizeof(comm)) != 0) {
        twids_strlcpy(comm, "?", sizeof(comm));
    }
    if (twids_kv_get(payload, "detail", detail, sizeof(detail)) != 0) {
        detail[0] = '\0';
    }
    {
        char tmp[32];
        twids_kv_get(payload, "pid", tmp, sizeof(tmp));
        pid = parse_long_arg(tmp, 0);
        twids_kv_get(payload, "ppid", tmp, sizeof(tmp));
        ppid = parse_long_arg(tmp, 0);
        twids_kv_get(payload, "uid", tmp, sizeof(tmp));
        uid = parse_long_arg(tmp, -1);
    }

    if (strcmp(type, "fork") == 0) {
        evtype = TWIDS_EV_FORK;
        twids_mutex_lock(&d->lock);
        d->stat_forks++;
        twids_mutex_unlock(&d->lock);
    } else if (strcmp(type, "exit") == 0) {
        evtype = TWIDS_EV_EXIT;
        twids_mutex_lock(&d->lock);
        d->stat_exits++;
        twids_mutex_unlock(&d->lock);
    } else if (strcmp(type, "gui-open") == 0) {
        evtype = TWIDS_EV_GUI_OPEN;
        twids_mutex_lock(&d->lock);
        d->stat_gui++;
        twids_mutex_unlock(&d->lock);
    } else if (strcmp(type, "gui-close") == 0) {
        evtype = TWIDS_EV_GUI_CLOSE;
        twids_mutex_lock(&d->lock);
        d->stat_gui++;
        twids_mutex_unlock(&d->lock);
    } else if (strcmp(type, "alert") == 0) {
        evtype = TWIDS_EV_ALERT;
    } else {
        evtype = TWIDS_EV_ALERT;
    }
    twids_eventlog_add(&d->events, evtype, pid, ppid, uid, comm,
                       "%s", detail);
    if (evtype == TWIDS_EV_ALERT || evtype == TWIDS_EV_FORK) {
        twids_log(TWIDS_LOG_DEBUG, "hook event type=%s pid=%ld comm=%s %s",
                  type, pid, comm, detail);
    }
}

/* ------------------------------------------------------------------ */
/* check-exec (synchronous hook decision)                             */
/* ------------------------------------------------------------------ */

static int cmd_check_exec(struct twids_daemon *d, int argc, char **argv,
                          struct twids_buf *out)
{
    const char *path;
    const char *argv0 = "";
    const char *comm = "?";
    long pid = 0;
    long ppid = 0;
    char reason[192];
    int verdict;
    int denied;
    char detail[512];

    if (argc < 2) {
        return reply_err(out, TWIDS_BADREQ, "usage: check-exec <path> ...");
    }
    path = argv[1];
    if (argc > 2) argv0 = argv[2];
    if (argc > 3) comm = argv[3];
    if (argc > 4) pid = parse_long_arg(argv[4], 0);
    if (argc > 5) ppid = parse_long_arg(argv[5], 0);

    reason[0] = '\0';
    verdict = twids_policy_check_exec(&d->policy, path, comm, reason,
                                      sizeof(reason));
    denied = (verdict == TWIDS_VERDICT_DENY && d->policy.enforce);
    twids_mutex_lock(&d->lock);
    d->stat_execs++;
    if (denied) {
        d->stat_execs_denied++;
    }
    twids_mutex_unlock(&d->lock);
    twids_snprintf(detail, sizeof(detail), "path=%s argv0=%s verdict=%s%s%s",
                   path, argv0,
                   verdict == TWIDS_VERDICT_DENY ?
                       (denied ? "denied" : "deny-monitor") : "allow",
                   reason[0] != '\0' ? " reason=" : "",
                   reason[0] != '\0' ? reason : "");
    twids_eventlog_add(&d->events,
                       verdict == TWIDS_VERDICT_DENY && !denied
                           ? TWIDS_EV_ALERT : TWIDS_EV_EXEC,
                       pid, ppid, -1, comm, "%s", detail);
    if (verdict == TWIDS_VERDICT_DENY) {
        twids_log(denied ? TWIDS_LOG_WARN : TWIDS_LOG_INFO,
                  "exec %s: %s (%s) comm=%s pid=%ld",
                  denied ? "DENIED" : "flagged", path, reason, comm, pid);
    }
    if (denied) {
        twids_buf_appendf(out, "deny %s\n", reason);
        return TWIDS_DENIED;
    }
    twids_buf_append(out, "allow\n");
    return TWIDS_OK;
}

/* ------------------------------------------------------------------ */
/* launch / hooks / control                                           */
/* ------------------------------------------------------------------ */

static int cmd_launch(struct twids_daemon *d, int argc, char **argv,
                      struct twids_buf *out)
{
    char err[256];

    if (argc < 2) {
        return reply_err(out, TWIDS_BADREQ, "usage: launch <program> [args...]");
    }
    err[0] = '\0';
    if (twidsd_launch(d, argc, argv, out, err, sizeof(err)) != 0) {
        return reply_err(out, TWIDS_ERR, err);
    }
    return TWIDS_OK;
}

static int cmd_hooks(struct twids_daemon *d, struct twids_buf *out)
{
    FILE *fp;
    int present;

    fp = fopen(d->cfg.hook_library, "rb");
    present = fp != NULL;
    if (fp != NULL) {
        fclose(fp);
    }
    twids_buf_append_kv(out, "hook_engine", "%s", twids_hook_engine_name());
    twids_buf_append_kv(out, "hook_supported", "%d", twids_hook_supported());
    twids_buf_append_kv(out, "hook_library", "%s", d->cfg.hook_library);
    twids_buf_append_kv(out, "hook_library_present", "%d", present);
    twids_buf_append_kv(out, "hooks_installed", "%d",
        twids_platform_hooks_installed(d->cfg.hook_library) ? 1 : 0);
#ifdef TWIDS_OS_WINDOWS
    twids_buf_append_kv(out, "deployment", "IAT patch + AppInit_DLLs + launch injection");
#else
    twids_buf_append_kv(out, "deployment", "GOT patch + LD_PRELOAD");
    twids_buf_append_kv(out, "preload_hint", "LD_PRELOAD=%s",
                        d->cfg.hook_library);
#endif
    twids_buf_append_kv(out, "launch_hint", "twidsctl launch <program> [args...]");
    return TWIDS_OK;
}

static int cmd_install_hooks(struct twids_daemon *d, struct twids_buf *out,
                             int install)
{
    char err[256];

    err[0] = '\0';
    if (install) {
        if (twids_platform_install_hooks(d->cfg.hook_library, err,
                                         sizeof(err)) != 0) {
            return reply_err(out, TWIDS_ERR, err);
        }
        twids_eventlog_add(&d->events, TWIDS_EV_POLICY, twids_getpid(), 0,
                           twids_getuid(), "twidsd", "event=install-hooks path=%s",
                           d->cfg.hook_library);
        twids_buf_appendf(out, "installed=%s\n", d->cfg.hook_library);
    } else {
        if (twids_platform_uninstall_hooks(d->cfg.hook_library, err,
                                           sizeof(err)) != 0) {
            return reply_err(out, TWIDS_ERR, err);
        }
        twids_eventlog_add(&d->events, TWIDS_EV_POLICY, twids_getpid(), 0,
                           twids_getuid(), "twidsd", "event=uninstall-hooks path=%s",
                           d->cfg.hook_library);
        twids_buf_appendf(out, "uninstalled=%s\n", d->cfg.hook_library);
    }
    return TWIDS_OK;
}

static int cmd_protect(struct twids_daemon *d, int argc, char **argv,
                       struct twids_buf *out)
{
    char err[256];
    long pid;

    if (argc < 2) {
        return reply_err(out, TWIDS_BADREQ, "usage: protect <pid>");
    }
    pid = parse_long_arg(argv[1], -1);
    if (pid <= 0) {
        return reply_err(out, TWIDS_BADREQ, "invalid pid");
    }
    err[0] = '\0';
    if (twids_platform_inject(d->cfg.hook_library, pid, err, sizeof(err)) != 0) {
        return reply_err(out, TWIDS_ERR, err);
    }
    twids_buf_appendf(out, "protected_pid=%ld\n", pid);
    return TWIDS_OK;
}

static int cmd_policy_set(struct twids_daemon *d, int argc, char **argv,
                          struct twids_buf *out)
{
    struct twids_config tmp;
    struct twids_policy tp;
    char err[256];

    if (argc < 3) {
        return reply_err(out, TWIDS_BADREQ, "usage: policy-set <key> <value>");
    }
    tmp = d->cfg;
    err[0] = '\0';
    if (twids_config_set(&tmp, argv[1], argv[2], err, sizeof(err)) != 0) {
        return reply_err(out, TWIDS_BADREQ, err);
    }
    if (twids_policy_build(&tp, &tmp, err, sizeof(err)) != 0) {
        return reply_err(out, TWIDS_BADREQ, err);
    }
    twids_mutex_lock(&d->lock);
    d->cfg = tmp;
    d->policy = tp;
    twids_mutex_unlock(&d->lock);
    twids_conntable_reset_verdicts(&d->conns);
    twids_eventlog_add(&d->events, TWIDS_EV_POLICY, twids_getpid(), 0,
                       twids_getuid(), "twidsd", "event=policy-set key=%s value=%s",
                       argv[1], argv[2]);
    twids_log(TWIDS_LOG_INFO, "policy changed: %s=%s (mode=%s enforce=%d)",
              argv[1], argv[2], d->cfg.mode, d->cfg.enforce);
    twids_buf_appendf(out, "updated=%s value=%s\n", argv[1], argv[2]);
    return TWIDS_OK;
}

static int cmd_reload(struct twids_daemon *d, struct twids_buf *out)
{
    struct twids_config tmp;
    struct twids_policy tp;
    char err[256];

    tmp = d->cfg;
    err[0] = '\0';
    if (twids_config_load(&tmp, d->cfg.config_path, err, sizeof(err)) != 0) {
        return reply_err(out, TWIDS_ERR, err);
    }
    if (twids_policy_build(&tp, &tmp, err, sizeof(err)) != 0) {
        return reply_err(out, TWIDS_ERR, err);
    }
    twids_mutex_lock(&d->lock);
    d->cfg = tmp;
    d->policy = tp;
    twids_mutex_unlock(&d->lock);
    twids_conntable_reset_verdicts(&d->conns);
    twids_eventlog_add(&d->events, TWIDS_EV_POLICY, twids_getpid(), 0,
                       twids_getuid(), "twidsd", "event=reload path=%s",
                       d->cfg.config_path);
    twids_log(TWIDS_LOG_INFO, "configuration reloaded from %s (mode=%s)",
              d->cfg.config_path, d->cfg.mode);
    twids_buf_appendf(out, "reloaded=%s mode=%s\n", d->cfg.config_path,
                      d->cfg.mode);
    return TWIDS_OK;
}

static int cmd_help(struct twids_buf *out)
{
    twids_buf_append(out,
        "commands:\n"
        "  ping\n"
        "  status\n"
        "  version\n"
        "  conns\n"
        "  drop <id|all>\n"
        "  events [count]\n"
        "  events-since <seq> [count]\n"
        "  cursor\n"
        "  policy\n"
        "  policy-set <key> <value>\n"
        "  policy-save\n"
        "  reload\n"
        "  launch <program> [args...]\n"
        "  protect <pid>\n"
        "  hooks\n"
        "  install-hooks\n"
        "  uninstall-hooks\n"
        "  check-exec <path> [argv0] [comm] [pid] [ppid]\n"
        "  shutdown\n");
    return TWIDS_OK;
}

int twidsd_dispatch(struct twids_daemon *d, int argc, char **argv,
                    struct twids_buf *out, int *stop_after)
{
    const char *cmd = argv[0];

    if (strcmp(cmd, "ping") == 0) {
        twids_buf_append(out, "pong\n");
        return TWIDS_OK;
    }
    if (strcmp(cmd, "status") == 0) {
        return cmd_status(d, out);
    }
    if (strcmp(cmd, "version") == 0) {
        twids_buf_appendf(out, "twidsd %s\nprotocol=1\nengine=%s\n",
                          twids_version(), twids_hook_engine_name());
        return TWIDS_OK;
    }
    if (strcmp(cmd, "events") == 0) {
        return cmd_events(d, argc, argv, out, 0);
    }
    if (strcmp(cmd, "events-since") == 0) {
        return cmd_events(d, argc, argv, out, 1);
    }
    if (strcmp(cmd, "cursor") == 0) {
        twids_buf_appendf(out, "seq=%lu\n", twids_eventlog_cursor(&d->events));
        return TWIDS_OK;
    }
    if (strcmp(cmd, "conns") == 0) {
        return cmd_conns(d, out);
    }
    if (strcmp(cmd, "drop") == 0) {
        return cmd_drop(d, argc, argv, out);
    }
    if (strcmp(cmd, "policy") == 0) {
        twids_config_format(&d->cfg, out);
        return TWIDS_OK;
    }
    if (strcmp(cmd, "policy-set") == 0) {
        return cmd_policy_set(d, argc, argv, out);
    }
    if (strcmp(cmd, "policy-save") == 0) {
        char err[256];
        err[0] = '\0';
        if (twids_config_save(&d->cfg, d->cfg.config_path, err,
                              sizeof(err)) != 0) {
            return reply_err(out, TWIDS_ERR, err);
        }
        twids_buf_appendf(out, "saved=%s\n", d->cfg.config_path);
        return TWIDS_OK;
    }
    if (strcmp(cmd, "reload") == 0) {
        return cmd_reload(d, out);
    }
    if (strcmp(cmd, "launch") == 0) {
        return cmd_launch(d, argc, argv, out);
    }
    if (strcmp(cmd, "protect") == 0) {
        return cmd_protect(d, argc, argv, out);
    }
    if (strcmp(cmd, "hooks") == 0) {
        return cmd_hooks(d, out);
    }
    if (strcmp(cmd, "install-hooks") == 0) {
        return cmd_install_hooks(d, out, 1);
    }
    if (strcmp(cmd, "uninstall-hooks") == 0) {
        return cmd_install_hooks(d, out, 0);
    }
    if (strcmp(cmd, "check-exec") == 0) {
        return cmd_check_exec(d, argc, argv, out);
    }
    if (strcmp(cmd, "shutdown") == 0) {
        *stop_after = 1;
        twids_eventlog_add(&d->events, TWIDS_EV_DAEMON, twids_getpid(), 0,
                           twids_getuid(), "twidsd", "event=shutdown");
        twids_buf_append(out, "shutting down\n");
        return TWIDS_OK;
    }
    if (strcmp(cmd, "help") == 0) {
        return cmd_help(out);
    }
    twids_buf_appendf(out, "unknown command '%s'\n", cmd);
    return TWIDS_BADREQ;
}
