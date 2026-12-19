/*
 * TWIDS - bounded, thread safe event history.
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#ifndef TWIDS_EVENTLOG_H
#define TWIDS_EVENTLOG_H

#include "twids/platform.h"
#include "twids/buf.h"

enum twids_event_type {
    TWIDS_EV_DAEMON = 1,
    TWIDS_EV_EXEC,
    TWIDS_EV_FORK,
    TWIDS_EV_EXIT,
    TWIDS_EV_GUI_OPEN,
    TWIDS_EV_GUI_CLOSE,
    TWIDS_EV_CONN_OPEN,
    TWIDS_EV_CONN_DENY,
    TWIDS_EV_CONN_DROP,
    TWIDS_EV_POLICY,
    TWIDS_EV_ALERT
};

struct twids_event {
    unsigned long seq;
    unsigned long ts;               /* epoch seconds */
    int type;
    long pid;
    long ppid;
    long uid;
    char comm[TWIDS_COMM_MAX];
    char detail[768];
};

struct twids_eventlog {
    struct twids_event *items;
    int cap;
    int count;
    int head;                       /* next write slot */
    unsigned long next_seq;
    twids_mutex_t lock;
};

int  twids_eventlog_init(struct twids_eventlog *l, int capacity);
void twids_eventlog_free(struct twids_eventlog *l);
int  twids_eventlog_add(struct twids_eventlog *l, int type, long pid,
                        long ppid, long uid, const char *comm,
                        const char *fmt, ...);
int  twids_eventlog_since(struct twids_eventlog *l, unsigned long seq,
                          struct twids_event *out, int max);
int  twids_eventlog_snapshot(struct twids_eventlog *l,
                             struct twids_event *out, int max);
int  twids_eventlog_count(struct twids_eventlog *l);
unsigned long twids_eventlog_cursor(struct twids_eventlog *l);
void twids_eventlog_format(const struct twids_event *ev, struct twids_buf *b);
const char *twids_event_type_name(int type);

#endif /* TWIDS_EVENTLOG_H */
