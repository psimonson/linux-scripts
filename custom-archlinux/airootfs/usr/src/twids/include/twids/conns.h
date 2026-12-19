/*
 * TWIDS - connection table and platform connection enumeration.
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#ifndef TWIDS_CONNS_H
#define TWIDS_CONNS_H

#include "twids/platform.h"
#include "twids/buf.h"

enum twids_conn_state {
    TWIDS_TCP_ESTABLISHED = 1,
    TWIDS_TCP_SYN_SENT,
    TWIDS_TCP_SYN_RECV,
    TWIDS_TCP_FIN_WAIT1,
    TWIDS_TCP_FIN_WAIT2,
    TWIDS_TCP_TIME_WAIT,
    TWIDS_TCP_CLOSE,
    TWIDS_TCP_CLOSE_WAIT,
    TWIDS_TCP_LAST_ACK,
    TWIDS_TCP_LISTEN,
    TWIDS_TCP_CLOSING,
    TWIDS_TCP_UNKNOWN
};

struct twids_conn_info {
    unsigned long id;
    int family;                     /* 4 or 6 */
    int proto;                      /* 6 = tcp, 17 = udp */
    int state;
    unsigned char laddr[16];
    unsigned char raddr[16];
    unsigned short lport;
    unsigned short rport;
    long pid;
    long uid;
    char comm[TWIDS_COMM_MAX];
    unsigned long first_seen;
    unsigned long last_seen;
    int verdict;                    /* 0 unknown, 1 allow, 2 deny */
    char reason[128];
};

struct twids_conntable {
    struct twids_conn_info *items;
    int cap;
    int count;
    unsigned long next_id;
    twids_mutex_t lock;
};

int  twids_conntable_init(struct twids_conntable *t, int capacity);
void twids_conntable_free(struct twids_conntable *t);
int  twids_conntable_upsert(struct twids_conntable *t,
                            const struct twids_conn_info *in,
                            unsigned long *id_out, int *is_new);
int  twids_conntable_set_verdict(struct twids_conntable *t, unsigned long id,
                                 int verdict, const char *reason);
int  twids_conntable_find(struct twids_conntable *t, unsigned long id,
                          struct twids_conn_info *out);
int  twids_conntable_snapshot(struct twids_conntable *t,
                              struct twids_conn_info *out, int max);
int  twids_conntable_expire(struct twids_conntable *t, unsigned long age_sec);
int  twids_conntable_count(struct twids_conntable *t);
void twids_conntable_clear(struct twids_conntable *t);
void twids_conntable_reset_verdicts(struct twids_conntable *t);
void twids_conn_format(const struct twids_conn_info *c, struct twids_buf *b,
                       int with_header);
const char *twids_conn_state_name(int state);

/* Implemented per platform (conns_linux.c / conns_win32.c) ---------------- */
int  twids_platform_scan(struct twids_conn_info *out, int max,
                         char *err, size_t errlen);
int  twids_platform_drop(const struct twids_conn_info *c,
                         char *err, size_t errlen);
const char *twids_platform_name(void);

#endif /* TWIDS_CONNS_H */
