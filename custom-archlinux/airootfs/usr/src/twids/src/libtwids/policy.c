/*
 * TWIDS - policy engine.
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#include "twids/policy.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(TWIDS_OS_WINDOWS)
# include <ws2tcpip.h>
#else
# include <arpa/inet.h>
#endif

static int parse_ip(int family, const char *text, unsigned char *out)
{
#if defined(TWIDS_OS_WINDOWS)
    return InetPtonA(family == 4 ? AF_INET : AF_INET6, text, out) == 1 ? 0 : -1;
#else
    return inet_pton(family == 4 ? AF_INET : AF_INET6, text, out) == 1 ? 0 : -1;
#endif
}

int twids_parse_cidr(const char *text, struct twids_cidr *out)
{
    char tmp[128];
    char *slash;
    long bits;
    size_t n;

    if (text == NULL || out == NULL) {
        return -1;
    }
    twids_strlcpy(tmp, text, sizeof(tmp));
    slash = strchr(tmp, '/');
    if (slash != NULL) {
        *slash = '\0';
        if (twids_parse_long(slash + 1, &bits) != 0) {
            return -1;
        }
    } else {
        bits = -1;
    }
    memset(out, 0, sizeof(*out));
    n = strlen(tmp);
    if (strchr(tmp, ':') != NULL) {
        out->family = 6;
        if (parse_ip(6, tmp, out->addr) != 0) {
            return -1;
        }
        if (bits < 0) {
            bits = 128;
        }
        if (bits > 128) {
            return -1;
        }
    } else {
        out->family = 4;
        if (parse_ip(4, tmp, out->addr) != 0) {
            return -1;
        }
        if (bits < 0) {
            bits = 32;
        }
        if (bits > 32) {
            return -1;
        }
    }
    out->bits = (int)bits;
    (void)n;
    return 0;
}

int twids_parse_port_spec(const char *text, struct twids_port_range *out,
                          int max, char *err, size_t errlen)
{
    char tmp[512];
    char *tok;
    char *save;
    int n = 0;

    if (text == NULL) {
        return 0;
    }
    twids_strlcpy(tmp, text, sizeof(tmp));
    tok = strtok_r(tmp, ",", &save);
    while (tok != NULL && n < max) {
        char *s = twids_trim(tok);
        char *dash;
        long lo;
        long hi;
        if (*s == '\0') {
            tok = strtok_r(NULL, ",", &save);
            continue;
        }
        dash = strchr(s, '-');
        if (dash != NULL) {
            *dash = '\0';
            if (twids_parse_long(twids_trim(s), &lo) != 0 ||
                twids_parse_long(twids_trim(dash + 1), &hi) != 0) {
                twids_snprintf(err, errlen, "bad port range '%s'", s);
                return -1;
            }
        } else {
            if (twids_parse_long(s, &lo) != 0) {
                twids_snprintf(err, errlen, "bad port '%s'", s);
                return -1;
            }
            hi = lo;
        }
        if (lo < 0 || hi < 0 || lo > 65535 || hi > 65535 || lo > hi) {
            twids_snprintf(err, errlen, "port out of range '%s'", s);
            return -1;
        }
        out[n].lo = (unsigned short)lo;
        out[n].hi = (unsigned short)hi;
        n++;
        tok = strtok_r(NULL, ",", &save);
    }
    return n;
}

static int parse_patterns(const char *text, char out[][TWIDS_PATTERN_LEN],
                          int max, char *err, size_t errlen)
{
    char tmp[1024];
    char *tok;
    char *save;
    int n = 0;

    if (text == NULL || *text == '\0') {
        return 0;
    }
    twids_strlcpy(tmp, text, sizeof(tmp));
    tok = strtok_r(tmp, ",", &save);
    while (tok != NULL && n < max) {
        char *s = twids_trim(tok);
        if (*s != '\0') {
            if (strlen(s) >= TWIDS_PATTERN_LEN) {
                twids_snprintf(err, errlen, "pattern too long: %.40s", s);
                return -1;
            }
            twids_strlcpy(out[n], s, TWIDS_PATTERN_LEN);
            n++;
        }
        tok = strtok_r(NULL, ",", &save);
    }
    return n;
}

void twids_policy_init(struct twids_policy *p)
{
    memset(p, 0, sizeof(*p));
    p->enforce = 0;
    p->auto_drop = 1;
    p->watch_exec = 1;
    p->watch_gui = 1;
    p->watch_conns = 1;
}

int twids_policy_build(struct twids_policy *p, const struct twids_config *c,
                       char *err, size_t errlen)
{
    char tmp[1024];
    char *tok;
    char *save;
    int n;

    twids_policy_init(p);
    p->enforce = c->enforce;
    p->auto_drop = c->auto_drop;
    p->watch_exec = c->watch_exec;
    p->watch_gui = c->watch_gui;
    p->watch_conns = c->watch_conns;

    twids_strlcpy(tmp, c->allow_cidrs, sizeof(tmp));
    tok = strtok_r(tmp, ",", &save);
    while (tok != NULL && p->nallow < TWIDS_MAX_CIDRS) {
        char *s = twids_trim(tok);
        if (*s != '\0') {
            if (twids_parse_cidr(s, &p->allow[p->nallow]) != 0) {
                twids_snprintf(err, errlen, "bad CIDR '%s'", s);
                return -1;
            }
            p->nallow++;
        }
        tok = strtok_r(NULL, ",", &save);
    }

    n = twids_parse_port_spec(c->protect_ports, p->protect,
                              TWIDS_MAX_PORTS, err, errlen);
    if (n < 0) {
        return -1;
    }
    p->nprotect = n;

    n = twids_parse_port_spec(c->drop_ports, p->drop,
                              TWIDS_MAX_PORTS, err, errlen);
    if (n < 0) {
        return -1;
    }
    p->ndrop = n;

    n = parse_patterns(c->allow_exec, p->allow_exec,
                       TWIDS_MAX_PATTERNS, err, errlen);
    if (n < 0) {
        return -1;
    }
    p->nallow_exec = n;

    n = parse_patterns(c->deny_exec, p->deny_exec,
                       TWIDS_MAX_PATTERNS, err, errlen);
    if (n < 0) {
        return -1;
    }
    p->ndeny_exec = n;
    return 0;
}

static int prefix_match(const unsigned char *a, const unsigned char *b, int bits)
{
    int bytes = bits / 8;
    int rem = bits % 8;

    if (bytes > 0 && memcmp(a, b, (size_t)bytes) != 0) {
        return 0;
    }
    if (rem != 0) {
        unsigned char mask = (unsigned char)(0xff << (8 - rem));
        if ((a[bytes] & mask) != (b[bytes] & mask)) {
            return 0;
        }
    }
    return 1;
}

int twids_policy_addr_allowed(const struct twids_policy *p, int family,
                              const unsigned char *addr)
{
    int i;

    for (i = 0; i < p->nallow; i++) {
        if (p->allow[i].family != family) {
            continue;
        }
        if (prefix_match(p->allow[i].addr, addr, p->allow[i].bits)) {
            return 1;
        }
    }
    return 0;
}

static int port_in_ranges(const struct twids_port_range *r, int n,
                          unsigned short port)
{
    int i;

    for (i = 0; i < n; i++) {
        if (port >= r[i].lo && port <= r[i].hi) {
            return 1;
        }
    }
    return 0;
}

int twids_policy_port_protected(const struct twids_policy *p,
                                unsigned short port)
{
    return port_in_ranges(p->protect, p->nprotect, port) ||
           port_in_ranges(p->drop, p->ndrop, port);
}

static int comm_suspicious(const char *comm)
{
    static const char *names[] = {
        "sshd", "dropbear", "telnetd", "adbd", "vncserver", "x11vnc",
        "xrdp", "rdp", "teamviewer", "anydesk", "rustdesk", "sunlogin",
        "screen", "tmux"
    };
    size_t i;

    if (comm == NULL || comm[0] == '\0') {
        return 0;
    }
    for (i = 0; i < TWIDS_ARRAY_LEN(names); i++) {
        if (strstr(comm, names[i]) != NULL) {
            return 1;
        }
    }
    return 0;
}

static const char *base_name(const char *path)
{
    const char *p = strrchr(path, '/');
    const char *q = strrchr(path, '\\');
    if (q != NULL && (p == NULL || q > p)) {
        p = q;
    }
    return p != NULL ? p + 1 : path;
}

int twids_policy_check_exec(const struct twids_policy *p, const char *path,
                            const char *comm, char *reason, size_t reasonlen)
{
    int i;
    const char *base;

    if (reasonlen > 0) {
        reason[0] = '\0';
    }
    if (!p->watch_exec || path == NULL) {
        return TWIDS_VERDICT_ALLOW;
    }
    base = base_name(path);

    for (i = 0; i < p->ndeny_exec; i++) {
        if (twids_glob_match(p->deny_exec[i], path) ||
            twids_glob_match(p->deny_exec[i], base)) {
            twids_snprintf(reason, reasonlen, "matches deny_exec pattern '%s'",
                           p->deny_exec[i]);
            return TWIDS_VERDICT_DENY;
        }
    }
    if (p->nallow_exec > 0) {
        for (i = 0; i < p->nallow_exec; i++) {
            if (twids_glob_match(p->allow_exec[i], path) ||
                twids_glob_match(p->allow_exec[i], base)) {
                return TWIDS_VERDICT_ALLOW;
            }
        }
        twids_snprintf(reason, reasonlen,
                       "not in allow_exec list (comm=%s)",
                       comm != NULL ? comm : "?");
        return TWIDS_VERDICT_DENY;
    }
    return TWIDS_VERDICT_ALLOW;
}

int twids_policy_check_conn(const struct twids_policy *p, int family,
                            const unsigned char *laddr,
                            const unsigned char *raddr,
                            unsigned short lport, unsigned short rport,
                            const char *comm,
                            char *reason, size_t reasonlen)
{
    int lprot;
    int rprot;

    if (reasonlen > 0) {
        reason[0] = '\0';
    }
    if (!p->watch_conns) {
        return TWIDS_VERDICT_ALLOW;
    }
    (void)laddr;
    if (twids_policy_addr_allowed(p, family, raddr)) {
        return TWIDS_VERDICT_ALLOW;
    }
    if (port_in_ranges(p->drop, p->ndrop, rport)) {
        twids_snprintf(reason, reasonlen,
                       "remote port %u is on the drop list",
                       (unsigned int)rport);
        return TWIDS_VERDICT_DENY;
    }
    lprot = port_in_ranges(p->protect, p->nprotect, lport);
    rprot = port_in_ranges(p->protect, p->nprotect, rport);
    if (lprot) {
        twids_snprintf(reason, reasonlen,
                       "inbound to protected control port %u",
                       (unsigned int)lport);
        return TWIDS_VERDICT_DENY;
    }
    if (rprot) {
        twids_snprintf(reason, reasonlen,
                       "outbound to remote control port %u",
                       (unsigned int)rport);
        return TWIDS_VERDICT_DENY;
    }
    if (comm_suspicious(comm)) {
        twids_snprintf(reason, reasonlen,
                       "connection owned by control daemon '%s'",
                       comm != NULL ? comm : "?");
        return TWIDS_VERDICT_DENY;
    }
    return TWIDS_VERDICT_ALLOW;
}

void twids_format_ip(int family, const unsigned char *addr,
                     char *out, size_t outlen)
{
    if (outlen == 0) {
        return;
    }
#if defined(TWIDS_OS_WINDOWS)
    if (InetNtopA(family == 4 ? AF_INET : AF_INET6, addr, out,
                  (DWORD)outlen) == NULL) {
        twids_strlcpy(out, "?", outlen);
    }
#else
    if (inet_ntop(family == 4 ? AF_INET : AF_INET6, addr, out,
                  (socklen_t)outlen) == NULL) {
        twids_strlcpy(out, "?", outlen);
    }
#endif
}
