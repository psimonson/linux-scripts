/*
 * TWIDS - connection watcher thread: enumerate sockets, apply policy and
 * tear down connections that violate it.
 *
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#include "daemon_int.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

static void endpoints(const struct twids_conn_info *c,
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

static void bump(struct twids_daemon *d, unsigned long *counter)
{
    twids_mutex_lock(&d->lock);
    (*counter)++;
    twids_mutex_unlock(&d->lock);
}

static int watch_drop(struct twids_daemon *d, const struct twids_conn_info *c,
                      char *err, size_t errlen)
{
    char local[128];
    char remote[128];
    char reason[160];

    if (twids_platform_drop(c, err, errlen) != 0) {
        return -1;
    }
    endpoints(c, local, sizeof(local), remote, sizeof(remote));
    twids_snprintf(reason, sizeof(reason), "dropped by daemon");
    twids_conntable_set_verdict(&d->conns, c->id, TWIDS_VERDICT_DENY, reason);
    twids_log(TWIDS_LOG_WARN, "dropped %s -> %s pid=%ld comm=%s",
              local, remote, c->pid, c->comm);
    bump(d, &d->stat_conns_dropped);
    twids_eventlog_add(&d->events, TWIDS_EV_CONN_DROP, c->pid, 0, c->uid,
                       c->comm, "conn=%lu local=%s remote=%s verdict=dropped",
                       c->id, local, remote);
    return 0;
}

static void process_conn(struct twids_daemon *d, struct twids_conn_info *in)
{
    unsigned long id = 0;
    int is_new = 0;
    struct twids_conn_info cur;
    struct twids_policy pol;
    int enforce;
    int auto_drop;
    int grace_ms;
    char reason[128];
    char local[160];
    char remote[160];
    char err[160];

    in->last_seen = twids_now_sec();
    twids_conntable_upsert(&d->conns, in, &id, &is_new);
    if (twids_conntable_find(&d->conns, id, &cur) != 0) {
        return;
    }
    twids_mutex_lock(&d->lock);
    pol = d->policy;
    enforce = d->cfg.enforce;
    auto_drop = d->cfg.auto_drop;
    grace_ms = d->cfg.drop_grace_ms;
    twids_mutex_unlock(&d->lock);

    if (is_new || cur.verdict == 0) {
        int verdict;
        char stored[128];

        reason[0] = '\0';
        verdict = twids_policy_check_conn(&pol, cur.family, cur.laddr,
                                          cur.raddr, cur.lport, cur.rport,
                                          cur.comm, reason, sizeof(reason));
        if (verdict == TWIDS_VERDICT_DENY) {
            endpoints(&cur, local, sizeof(local), remote, sizeof(remote));
            twids_snprintf(stored, sizeof(stored), "denied: %s", reason);
            twids_conntable_set_verdict(&d->conns, id, TWIDS_VERDICT_DENY,
                                        stored);
            bump(d, &d->stat_conns_denied);
            twids_eventlog_add(&d->events, TWIDS_EV_CONN_DENY, cur.pid, 0,
                               cur.uid, cur.comm,
                               "conn=%lu proto=%s local=%s remote=%s verdict=deny "
                               "action=%s reason=%s", id,
                               cur.proto == 6 ? "tcp" : "udp",
                               local, remote,
                               enforce && auto_drop ? "drop" : "alert",
                               reason);
            twids_log(enforce ? TWIDS_LOG_WARN : TWIDS_LOG_INFO,
                      "%s connection %s -> %s pid=%ld comm=%s: %s",
                      enforce ? "DENIED" : "flagged", local, remote,
                      cur.pid, cur.comm, reason);
            if (enforce && auto_drop && grace_ms <= 0) {
                if (watch_drop(d, &cur, err, sizeof(err)) == 0) {
                    return;
                }
                twids_snprintf(stored, sizeof(stored), "drop-failed: %s", err);
                twids_conntable_set_verdict(&d->conns, id, TWIDS_VERDICT_DENY,
                                            stored);
                twids_log(TWIDS_LOG_ERROR, "drop failed for conn %lu: %s",
                          id, err);
                bump(d, &d->stat_errors);
            }
        } else {
            twids_conntable_set_verdict(&d->conns, id, TWIDS_VERDICT_ALLOW, "");
        }
        return;
    }

    if (cur.verdict == TWIDS_VERDICT_DENY && enforce && auto_drop &&
        strncmp(cur.reason, "dropped", 7) != 0 &&
        strncmp(cur.reason, "drop-failed", 11) != 0 &&
        strncmp(cur.reason, "denied:", 7) == 0) {
        unsigned long nows = twids_now_sec();
        if (grace_ms > 0 && nows >= cur.first_seen &&
            (nows - cur.first_seen) * 1000UL < (unsigned long)grace_ms) {
            return;
        }
        if (watch_drop(d, &cur, err, sizeof(err)) != 0) {
            char stored[128];
            twids_snprintf(stored, sizeof(stored), "drop-failed: %s", err);
            twids_conntable_set_verdict(&d->conns, id, TWIDS_VERDICT_DENY,
                                        stored);
            twids_log(TWIDS_LOG_ERROR, "drop failed for conn %lu: %s", id, err);
            bump(d, &d->stat_errors);
        }
    }
}

void twidsd_watch_loop(struct twids_daemon *d)
{
    struct twids_conn_info *scan;
    int max;
    unsigned long next_scan;
    int err_logged = 0;

    max = d->cfg.max_conns;
    if (max < 16) {
        max = 16;
    }
    scan = (struct twids_conn_info *)malloc((size_t)max * sizeof(*scan));
    if (scan == NULL) {
        twids_log(TWIDS_LOG_ERROR, "connection watcher: out of memory");
        return;
    }
    next_scan = twids_now_ms();

    while (!twidsd_stop_requested() && d->running) {
        unsigned long now = twids_now_ms();

        if (now >= next_scan) {
            char err[256];
            int n;
            int i;
            int interval = d->cfg.interval_ms;

            if (interval < 100) {
                interval = 100;
            }
            next_scan = now + (unsigned long)interval;
            err[0] = '\0';
            n = twids_platform_scan(scan, max, err, sizeof(err));
            if (n < 0) {
                bump(d, &d->stat_errors);
                if (!err_logged) {
                    twids_log(TWIDS_LOG_WARN, "connection scan: %s", err);
                    err_logged = 1;
                }
            } else {
                err_logged = 0;
                for (i = 0; i < n; i++) {
                    if (!d->running || twidsd_stop_requested()) {
                        break;
                    }
                    process_conn(d, &scan[i]);
                }
                twids_conntable_expire(&d->conns,
                    (unsigned long)(interval / 1000) * 10UL + 120UL);
            }
        }
        twids_sleep_ms(50);
    }
    free(scan);
}

void *twidsd_watch_entry(void *arg)
{
    twidsd_watch_loop((struct twids_daemon *)arg);
    return NULL;
}
