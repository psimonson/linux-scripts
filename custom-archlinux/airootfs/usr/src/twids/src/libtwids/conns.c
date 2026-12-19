/*
 * TWIDS - connection table.
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#include "twids/conns.h"
#include "twids/policy.h"

#include <stdlib.h>
#include <string.h>

int twids_conntable_init(struct twids_conntable *t, int capacity)
{
    if (capacity < 16) {
        capacity = 16;
    }
    memset(t, 0, sizeof(*t));
    t->items = (struct twids_conn_info *)calloc((size_t)capacity,
                                                sizeof(struct twids_conn_info));
    if (t->items == NULL) {
        return -1;
    }
    t->cap = capacity;
    t->next_id = 1;
    if (twids_mutex_init(&t->lock) != 0) {
        free(t->items);
        t->items = NULL;
        return -1;
    }
    return 0;
}

void twids_conntable_free(struct twids_conntable *t)
{
    if (t == NULL) {
        return;
    }
    if (t->items != NULL) {
        twids_mutex_destroy(&t->lock);
        free(t->items);
    }
    memset(t, 0, sizeof(*t));
}

static int same_tuple(const struct twids_conn_info *a,
                      const struct twids_conn_info *b)
{
    return a->family == b->family && a->proto == b->proto &&
           a->lport == b->lport && a->rport == b->rport &&
           memcmp(a->laddr, b->laddr, a->family == 4 ? 4 : 16) == 0 &&
           memcmp(a->raddr, b->raddr, a->family == 4 ? 4 : 16) == 0;
}

int twids_conntable_upsert(struct twids_conntable *t,
                           const struct twids_conn_info *in,
                           unsigned long *id_out, int *is_new)
{
    int i;
    int slot = -1;
    int oldest = 0;

    twids_mutex_lock(&t->lock);
    for (i = 0; i < t->count; i++) {
        if (same_tuple(&t->items[i], in)) {
            slot = i;
            break;
        }
    }
    if (slot >= 0) {
        struct twids_conn_info *e = &t->items[slot];
        e->state = in->state;
        e->last_seen = in->last_seen;
        e->pid = in->pid;
        e->uid = in->uid;
        twids_strlcpy(e->comm, in->comm, sizeof(e->comm));
        if (id_out != NULL) {
            *id_out = e->id;
        }
        if (is_new != NULL) {
            *is_new = 0;
        }
        twids_mutex_unlock(&t->lock);
        return 0;
    }
    if (t->count < t->cap) {
        slot = t->count++;
    } else {
        for (i = 1; i < t->count; i++) {
            if (t->items[i].last_seen < t->items[oldest].last_seen) {
                oldest = i;
            }
        }
        slot = oldest;
    }
    t->items[slot] = *in;
    t->items[slot].id = t->next_id++;
    t->items[slot].first_seen = in->last_seen;
    if (id_out != NULL) {
        *id_out = t->items[slot].id;
    }
    if (is_new != NULL) {
        *is_new = 1;
    }
    twids_mutex_unlock(&t->lock);
    return 0;
}

int twids_conntable_set_verdict(struct twids_conntable *t, unsigned long id,
                                int verdict, const char *reason)
{
    int i;
    int rc = -1;

    twids_mutex_lock(&t->lock);
    for (i = 0; i < t->count; i++) {
        if (t->items[i].id == id) {
            t->items[i].verdict = verdict;
            twids_strlcpy(t->items[i].reason, reason != NULL ? reason : "",
                          sizeof(t->items[i].reason));
            rc = 0;
            break;
        }
    }
    twids_mutex_unlock(&t->lock);
    return rc;
}

int twids_conntable_find(struct twids_conntable *t, unsigned long id,
                         struct twids_conn_info *out)
{
    int i;
    int rc = -1;

    twids_mutex_lock(&t->lock);
    for (i = 0; i < t->count; i++) {
        if (t->items[i].id == id) {
            *out = t->items[i];
            rc = 0;
            break;
        }
    }
    twids_mutex_unlock(&t->lock);
    return rc;
}

int twids_conntable_snapshot(struct twids_conntable *t,
                             struct twids_conn_info *out, int max)
{
    int i;
    int n = 0;

    twids_mutex_lock(&t->lock);
    for (i = 0; i < t->count && n < max; i++) {
        out[n++] = t->items[i];
    }
    twids_mutex_unlock(&t->lock);
    return n;
}

int twids_conntable_expire(struct twids_conntable *t, unsigned long age_sec)
{
    int i;
    int w = 0;
    unsigned long now = twids_now_sec();
    int removed = 0;

    twids_mutex_lock(&t->lock);
    for (i = 0; i < t->count; i++) {
        if (age_sec > 0 && now > t->items[i].last_seen &&
            now - t->items[i].last_seen > age_sec) {
            removed++;
            continue;
        }
        if (w != i) {
            t->items[w] = t->items[i];
        }
        w++;
    }
    t->count = w;
    twids_mutex_unlock(&t->lock);
    return removed;
}

int twids_conntable_count(struct twids_conntable *t)
{
    int n;
    twids_mutex_lock(&t->lock);
    n = t->count;
    twids_mutex_unlock(&t->lock);
    return n;
}

void twids_conntable_clear(struct twids_conntable *t)
{
    twids_mutex_lock(&t->lock);
    t->count = 0;
    twids_mutex_unlock(&t->lock);
}

void twids_conntable_reset_verdicts(struct twids_conntable *t)
{
    int i;

    twids_mutex_lock(&t->lock);
    for (i = 0; i < t->count; i++) {
        t->items[i].verdict = 0;
        t->items[i].reason[0] = '\0';
    }
    twids_mutex_unlock(&t->lock);
}

const char *twids_conn_state_name(int state)
{
    switch (state) {
    case TWIDS_TCP_ESTABLISHED: return "ESTABLISHED";
    case TWIDS_TCP_SYN_SENT:    return "SYN_SENT";
    case TWIDS_TCP_SYN_RECV:    return "SYN_RECV";
    case TWIDS_TCP_FIN_WAIT1:   return "FIN_WAIT1";
    case TWIDS_TCP_FIN_WAIT2:   return "FIN_WAIT2";
    case TWIDS_TCP_TIME_WAIT:   return "TIME_WAIT";
    case TWIDS_TCP_CLOSE:       return "CLOSE";
    case TWIDS_TCP_CLOSE_WAIT:  return "CLOSE_WAIT";
    case TWIDS_TCP_LAST_ACK:    return "LAST_ACK";
    case TWIDS_TCP_LISTEN:      return "LISTEN";
    case TWIDS_TCP_CLOSING:     return "CLOSING";
    default:                    return "UNKNOWN";
    }
}

static const char *verdict_name(int v)
{
    switch (v) {
    case TWIDS_VERDICT_ALLOW: return "allow";
    case TWIDS_VERDICT_DENY:  return "deny";
    default:                  return "new";
    }
}

void twids_conn_format(const struct twids_conn_info *c, struct twids_buf *b,
                       int with_header)
{
    char la[TWIDS_ADDR_MAX];
    char ra[TWIDS_ADDR_MAX];
    char local[96];
    char remote[96];

    twids_format_ip(c->family, c->laddr, la, sizeof(la));
    twids_format_ip(c->family, c->raddr, ra, sizeof(ra));
    if (c->family == 6) {
        twids_snprintf(local, sizeof(local), "[%s]:%u", la,
                       (unsigned int)c->lport);
        twids_snprintf(remote, sizeof(remote), "[%s]:%u", ra,
                       (unsigned int)c->rport);
    } else {
        twids_snprintf(local, sizeof(local), "%s:%u", la,
                       (unsigned int)c->lport);
        twids_snprintf(remote, sizeof(remote), "%s:%u", ra,
                       (unsigned int)c->rport);
    }
    if (with_header) {
        twids_buf_appendf(b,
            "%-5s %-5s %-11s %-24s %-24s %-7s %-7s %-12s %s\n",
            "ID", "PROTO", "STATE", "LOCAL", "REMOTE", "PID", "VERDICT",
            "PROCESS", "REASON");
    }
    twids_buf_appendf(b,
        "%-5lu %-5s %-11s %-24s %-24s %-7ld %-7s %-12s %s\n",
        c->id, c->proto == 6 ? "tcp" : "udp",
        twids_conn_state_name(c->state),
        local, remote, c->pid, verdict_name(c->verdict), c->comm, c->reason);
}
