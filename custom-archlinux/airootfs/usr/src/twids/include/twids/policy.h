/*
 * TWIDS - policy engine.
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#ifndef TWIDS_POLICY_H
#define TWIDS_POLICY_H

#include "twids/platform.h"
#include "twids/config.h"

#define TWIDS_MAX_CIDRS   32
#define TWIDS_MAX_PORTS   32
#define TWIDS_MAX_PATTERNS 32
#define TWIDS_PATTERN_LEN 192

struct twids_cidr {
    int family;                     /* 4 or 6 */
    unsigned char addr[16];
    int bits;
};

struct twids_port_range {
    unsigned short lo;
    unsigned short hi;
};

struct twids_policy {
    int enforce;
    int auto_drop;
    int watch_exec;
    int watch_gui;
    int watch_conns;

    struct twids_cidr allow[TWIDS_MAX_CIDRS];
    int nallow;

    struct twids_port_range protect[TWIDS_MAX_PORTS];
    int nprotect;

    struct twids_port_range drop[TWIDS_MAX_PORTS];
    int ndrop;

    char allow_exec[TWIDS_MAX_PATTERNS][TWIDS_PATTERN_LEN];
    int nallow_exec;

    char deny_exec[TWIDS_MAX_PATTERNS][TWIDS_PATTERN_LEN];
    int ndeny_exec;
};

enum twids_verdict {
    TWIDS_VERDICT_ALLOW = 1,
    TWIDS_VERDICT_DENY  = 2
};

void twids_policy_init(struct twids_policy *p);
int  twids_policy_build(struct twids_policy *p, const struct twids_config *c,
                        char *err, size_t errlen);
int  twids_policy_check_exec(const struct twids_policy *p, const char *path,
                             const char *comm, char *reason, size_t reasonlen);
int  twids_policy_check_conn(const struct twids_policy *p, int family,
                             const unsigned char *laddr,
                             const unsigned char *raddr,
                             unsigned short lport, unsigned short rport,
                             const char *comm,
                             char *reason, size_t reasonlen);
int  twids_policy_port_protected(const struct twids_policy *p,
                                 unsigned short port);
int  twids_policy_addr_allowed(const struct twids_policy *p, int family,
                               const unsigned char *addr);
int  twids_parse_cidr(const char *text, struct twids_cidr *out);
int  twids_parse_port_spec(const char *text, struct twids_port_range *out,
                           int max, char *err, size_t errlen);
void twids_format_ip(int family, const unsigned char *addr,
                     char *out, size_t outlen);

#endif /* TWIDS_POLICY_H */
