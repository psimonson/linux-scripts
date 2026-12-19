/*
 * TWIDS - bounded event history.
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#include "twids/eventlog.h"

#include <stdlib.h>
#include <string.h>

int twids_eventlog_init(struct twids_eventlog *l, int capacity)
{
    if (capacity < 1) {
        capacity = 1;
    }
    memset(l, 0, sizeof(*l));
    l->items = (struct twids_event *)calloc((size_t)capacity,
                                            sizeof(struct twids_event));
    if (l->items == NULL) {
        return -1;
    }
    l->cap = capacity;
    l->next_seq = 1;
    if (twids_mutex_init(&l->lock) != 0) {
        free(l->items);
        l->items = NULL;
        return -1;
    }
    return 0;
}

void twids_eventlog_free(struct twids_eventlog *l)
{
    if (l == NULL) {
        return;
    }
    if (l->items != NULL) {
        twids_mutex_destroy(&l->lock);
        free(l->items);
    }
    memset(l, 0, sizeof(*l));
}

int twids_eventlog_add(struct twids_eventlog *l, int type, long pid,
                       long ppid, long uid, const char *comm,
                       const char *fmt, ...)
{
    struct twids_event *ev;
    va_list ap;

    twids_mutex_lock(&l->lock);
    ev = &l->items[l->head];
    memset(ev, 0, sizeof(*ev));
    ev->seq = l->next_seq++;
    ev->ts = twids_now_sec();
    ev->type = type;
    ev->pid = pid;
    ev->ppid = ppid;
    ev->uid = uid;
    twids_strlcpy(ev->comm, comm != NULL && comm[0] != '\0' ? comm : "?",
                  sizeof(ev->comm));
    twids_sanitize(ev->comm);
    va_start(ap, fmt);
    if (fmt != NULL && *fmt != '\0') {
        twids_vsnprintf(ev->detail, sizeof(ev->detail), fmt, ap);
    } else {
        ev->detail[0] = '\0';
    }
    va_end(ap);
    twids_sanitize(ev->detail);

    l->head = (l->head + 1) % l->cap;
    if (l->count < l->cap) {
        l->count++;
    }
    twids_mutex_unlock(&l->lock);
    return 0;
}

unsigned long twids_eventlog_cursor(struct twids_eventlog *l)
{
    unsigned long seq;

    twids_mutex_lock(&l->lock);
    seq = l->next_seq - 1;
    twids_mutex_unlock(&l->lock);
    return seq;
}

int twids_eventlog_count(struct twids_eventlog *l)
{
    int n;

    twids_mutex_lock(&l->lock);
    n = l->count;
    twids_mutex_unlock(&l->lock);
    return n;
}

int twids_eventlog_since(struct twids_eventlog *l, unsigned long seq,
                         struct twids_event *out, int max)
{
    int i;
    int start;
    int total = 0;
    int skip;
    int copied = 0;

    if (max <= 0) {
        return 0;
    }
    twids_mutex_lock(&l->lock);
    start = (l->head - l->count + l->cap) % l->cap;
    for (i = 0; i < l->count; i++) {
        if (l->items[(start + i) % l->cap].seq > seq) {
            total++;
        }
    }
    skip = total > max ? total - max : 0;
    for (i = 0; i < l->count && copied < max; i++) {
        struct twids_event *ev = &l->items[(start + i) % l->cap];
        if (ev->seq <= seq) {
            continue;
        }
        if (skip > 0) {
            skip--;
            continue;
        }
        out[copied++] = *ev;
    }
    twids_mutex_unlock(&l->lock);
    return copied;
}

int twids_eventlog_snapshot(struct twids_eventlog *l,
                            struct twids_event *out, int max)
{
    return twids_eventlog_since(l, 0, out, max);
}

void twids_eventlog_format(const struct twids_event *ev, struct twids_buf *b)
{
    twids_buf_appendf(b,
        "seq=%lu time=%lu type=%s pid=%ld ppid=%ld uid=%ld comm=%s%s%s\n",
        ev->seq, ev->ts, twids_event_type_name(ev->type),
        ev->pid, ev->ppid, ev->uid, ev->comm,
        ev->detail[0] != '\0' ? " " : "", ev->detail);
}

const char *twids_event_type_name(int type)
{
    switch (type) {
    case TWIDS_EV_DAEMON:    return "daemon";
    case TWIDS_EV_EXEC:      return "exec";
    case TWIDS_EV_FORK:      return "fork";
    case TWIDS_EV_EXIT:      return "exit";
    case TWIDS_EV_GUI_OPEN:  return "gui-open";
    case TWIDS_EV_GUI_CLOSE: return "gui-close";
    case TWIDS_EV_CONN_OPEN: return "conn-open";
    case TWIDS_EV_CONN_DENY: return "conn-deny";
    case TWIDS_EV_CONN_DROP: return "conn-drop";
    case TWIDS_EV_POLICY:    return "policy";
    case TWIDS_EV_ALERT:     return "alert";
    default:                 return "unknown";
    }
}
