/*
 * TWIDS - Linux/Android connection enumeration (/proc) and TCP reset via
 * the sock_diag netlink interface.
 *
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#include "twids/conns.h"

#ifndef TWIDS_OS_WINDOWS

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__linux__) || defined(__ANDROID__)

#include <arpa/inet.h>
#include <dirent.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#include <unistd.h>

#if defined(__ANDROID__) || \
    (defined(HAVE_LINUX_NETLINK_H) && defined(HAVE_LINUX_SOCK_DIAG_H) && \
     defined(HAVE_LINUX_INET_DIAG_H))
# include <linux/netlink.h>
# include <linux/sock_diag.h>
# include <linux/inet_diag.h>
# define TWIDS_HAVE_SOCK_DIAG 1
#endif

#ifndef SOCK_DESTROY
# define SOCK_DESTROY 21
#endif

#define TWIDS_INODE_MAX 16384

struct inode_ent {
    unsigned long inode;
    long pid;
};

struct inode_map {
    struct inode_ent *items;
    int count;
    int cap;
};

static int inode_map_add(struct inode_map *m, unsigned long inode, long pid)
{
    if (m->count >= m->cap) {
        int ncap = m->cap == 0 ? 256 : m->cap * 2;
        struct inode_ent *p;
        if (ncap > TWIDS_INODE_MAX) {
            ncap = TWIDS_INODE_MAX;
        }
        if (m->count >= ncap) {
            return -1;
        }
        p = (struct inode_ent *)realloc(m->items,
                                        (size_t)ncap * sizeof(*p));
        if (p == NULL) {
            return -1;
        }
        m->items = p;
        m->cap = ncap;
    }
    m->items[m->count].inode = inode;
    m->items[m->count].pid = pid;
    m->count++;
    return 0;
}

static long inode_map_lookup(const struct inode_map *m, unsigned long inode)
{
    int i;
    for (i = m->count - 1; i >= 0; i--) {
        if (m->items[i].inode == inode) {
            return m->items[i].pid;
        }
    }
    return 0;
}

static void build_inode_map(struct inode_map *m)
{
    DIR *proc;
    struct dirent *de;

    memset(m, 0, sizeof(*m));
    proc = opendir("/proc");
    if (proc == NULL) {
        return;
    }
    while ((de = readdir(proc)) != NULL) {
        char path[64];
        DIR *fds;
        struct dirent *fd;
        long pid;
        char *end;

        if (de->d_name[0] < '0' || de->d_name[0] > '9') {
            continue;
        }
        pid = strtol(de->d_name, &end, 10);
        if (*end != '\0' || pid <= 0) {
            continue;
        }
        twids_snprintf(path, sizeof(path), "/proc/%ld/fd", pid);
        fds = opendir(path);
        if (fds == NULL) {
            continue;
        }
        while ((fd = readdir(fds)) != NULL) {
            char link[128];
            char target[256];
            ssize_t n;
            unsigned long inode;

            if (fd->d_name[0] == '.') {
                continue;
            }
            twids_snprintf(link, sizeof(link), "/proc/%ld/fd/%s",
                           pid, fd->d_name);
            n = readlink(link, target, sizeof(target) - 1);
            if (n <= 0) {
                continue;
            }
            target[n] = '\0';
            if (sscanf(target, "socket:[%lu]", &inode) == 1) {
                inode_map_add(m, inode, pid);
            }
        }
        closedir(fds);
    }
    closedir(proc);
}

static int decode_addr(const char *hex, unsigned char *out, int *family)
{
    size_t len = strlen(hex);
    size_t i;

    memset(out, 0, 16);
    if (len == 8) {
        unsigned long v = strtoul(hex, NULL, 16);
        out[0] = (unsigned char)(v & 0xff);
        out[1] = (unsigned char)((v >> 8) & 0xff);
        out[2] = (unsigned char)((v >> 16) & 0xff);
        out[3] = (unsigned char)((v >> 24) & 0xff);
        *family = 4;
        return 0;
    }
    if (len == 32) {
        for (i = 0; i < 4; i++) {
            char word[9];
            unsigned long v;
            memcpy(word, hex + i * 8, 8);
            word[8] = '\0';
            v = strtoul(word, NULL, 16);
            out[i * 4 + 0] = (unsigned char)(v & 0xff);
            out[i * 4 + 1] = (unsigned char)((v >> 8) & 0xff);
            out[i * 4 + 2] = (unsigned char)((v >> 16) & 0xff);
            out[i * 4 + 3] = (unsigned char)((v >> 24) & 0xff);
        }
        *family = 6;
        return 0;
    }
    return -1;
}

static int tcp_state(int hexstate)
{
    switch (hexstate) {
    case 0x01: return TWIDS_TCP_ESTABLISHED;
    case 0x02: return TWIDS_TCP_SYN_SENT;
    case 0x03: return TWIDS_TCP_SYN_RECV;
    case 0x04: return TWIDS_TCP_FIN_WAIT1;
    case 0x05: return TWIDS_TCP_FIN_WAIT2;
    case 0x06: return TWIDS_TCP_TIME_WAIT;
    case 0x07: return TWIDS_TCP_CLOSE;
    case 0x08: return TWIDS_TCP_CLOSE_WAIT;
    case 0x09: return TWIDS_TCP_LAST_ACK;
    case 0x0a: return TWIDS_TCP_LISTEN;
    case 0x0b: return TWIDS_TCP_CLOSING;
    default:   return TWIDS_TCP_UNKNOWN;
    }
}

static int parse_proc_file(const char *path, struct twids_conn_info *out,
                           int max, int *count,
                           const struct inode_map *map)
{
    FILE *fp;
    char line[512];

    fp = fopen(path, "r");
    if (fp == NULL) {
        return -1;
    }
    if (fgets(line, (int)sizeof(line), fp) == NULL) {
        fclose(fp);
        return 0;
    }
    while (fgets(line, (int)sizeof(line), fp) != NULL && *count < max) {
        unsigned int sl;
        char local[64];
        char remote[64];
        unsigned int st;
        unsigned int uid;
        unsigned long inode;
        char *colon;
        unsigned long lport;
        unsigned long rport;
        unsigned char laddr[16];
        unsigned char raddr[16];
        int family;
        struct twids_conn_info *c;
        long pid;

        if (sscanf(line, "%u: %63s %63s %x %*s %*s %*s %u %*u %lu",
                   &sl, local, remote, &st, &uid, &inode) != 6) {
            continue;
        }
        (void)sl;
        colon = strchr(local, ':');
        if (colon == NULL) {
            continue;
        }
        *colon = '\0';
        lport = strtoul(colon + 1, NULL, 16);
        colon = strchr(remote, ':');
        if (colon == NULL) {
            continue;
        }
        *colon = '\0';
        rport = strtoul(colon + 1, NULL, 16);
        if (rport == 0) {
            continue;
        }
        if (decode_addr(local, laddr, &family) != 0 ||
            decode_addr(remote, raddr, &family) != 0) {
            continue;
        }
        if (family == 4 && raddr[0] == 0 && raddr[1] == 0 &&
            raddr[2] == 0 && raddr[3] == 0) {
            continue;
        }
        c = &out[*count];
        memset(c, 0, sizeof(*c));
        c->family = family;
        c->proto = 6;
        c->state = tcp_state((int)st);
        memcpy(c->laddr, laddr, 16);
        memcpy(c->raddr, raddr, 16);
        c->lport = (unsigned short)lport;
        c->rport = (unsigned short)rport;
        c->uid = (long)uid;
        c->last_seen = twids_now_sec();
        pid = inode != 0 ? inode_map_lookup(map, inode) : 0;
        c->pid = pid;
        if (pid > 0) {
            twids_get_comm(pid, c->comm, sizeof(c->comm));
        } else {
            twids_strlcpy(c->comm, "?", sizeof(c->comm));
        }
        (*count)++;
    }
    fclose(fp);
    return 0;
}

int twids_platform_scan(struct twids_conn_info *out, int max,
                        char *err, size_t errlen)
{
    struct inode_map map;
    int count = 0;

    if (out == NULL || max <= 0) {
        return 0;
    }
    build_inode_map(&map);
    if (parse_proc_file("/proc/net/tcp", out, max, &count, &map) != 0) {
        twids_snprintf(err, errlen, "cannot read /proc/net/tcp: %s",
                       strerror(errno));
        free(map.items);
        return -1;
    }
    parse_proc_file("/proc/net/tcp6", out, max, &count, &map);
    free(map.items);
    return count;
}

int twids_platform_drop(const struct twids_conn_info *c,
                        char *err, size_t errlen)
{
#if defined(TWIDS_HAVE_SOCK_DIAG)
    int fd;
    struct sockaddr_nl nladdr;
    struct {
        struct nlmsghdr nlh;
        struct inet_diag_req_v2 req;
    } req;
    char buf[512];
    ssize_t n;
    struct timeval tv;
    struct nlmsghdr *nlh;

    fd = socket(AF_NETLINK, SOCK_RAW, NETLINK_SOCK_DIAG);
    if (fd < 0) {
        twids_snprintf(err, errlen, "netlink socket: %s", strerror(errno));
        return -1;
    }
    tv.tv_sec = 1;
    tv.tv_usec = 0;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    memset(&nladdr, 0, sizeof(nladdr));
    nladdr.nl_family = AF_NETLINK;
    memset(&req, 0, sizeof(req));
    req.nlh.nlmsg_len = NLMSG_LENGTH(sizeof(req.req));
    req.nlh.nlmsg_type = SOCK_DESTROY;
    req.nlh.nlmsg_flags = NLM_F_REQUEST;
    req.nlh.nlmsg_seq = 1;
    req.req.sdiag_family = (unsigned char)(c->family == 4 ? AF_INET : AF_INET6);
    req.req.sdiag_protocol = IPPROTO_TCP;
    req.req.idiag_states = 0;
    req.req.id.idiag_sport = htons(c->lport);
    req.req.id.idiag_dport = htons(c->rport);
    memcpy(req.req.id.idiag_src, c->laddr, 16);
    memcpy(req.req.id.idiag_dst, c->raddr, 16);

    if (sendto(fd, &req, req.nlh.nlmsg_len, 0,
               (struct sockaddr *)&nladdr, sizeof(nladdr)) < 0) {
        twids_snprintf(err, errlen, "SOCK_DESTROY send: %s", strerror(errno));
        close(fd);
        return -1;
    }
    n = recv(fd, buf, sizeof(buf), 0);
    close(fd);
    if (n < 0) {
        twids_snprintf(err, errlen, "SOCK_DESTROY recv: %s", strerror(errno));
        return -1;
    }
    nlh = (struct nlmsghdr *)buf;
    if (nlh->nlmsg_type == NLMSG_ERROR) {
        struct nlmsgerr *e = (struct nlmsgerr *)NLMSG_DATA(nlh);
        if (e->error != 0) {
            int errnum = -e->error;
            if (errnum == EPERM) {
                twids_strlcpy(err, "SOCK_DESTROY denied: CAP_NET_ADMIN required",
                              errlen);
            } else {
                twids_snprintf(err, errlen, "SOCK_DESTROY: %s",
                               strerror(errnum));
            }
            return -1;
        }
        return 0;
    }
    twids_strlcpy(err, "unexpected netlink reply", errlen);
    return -1;
#else
    (void)c;
    twids_strlcpy(err, "sock_diag is not available on this build", errlen);
    return -1;
#endif
}

const char *twids_platform_name(void)
{
#if defined(__ANDROID__)
    return "android";
#else
    return "linux";
#endif
}

#else /* !linux */

int twids_platform_scan(struct twids_conn_info *out, int max,
                        char *err, size_t errlen)
{
    (void)out;
    (void)max;
    twids_strlcpy(err, "connection scanning unsupported on this platform",
                  errlen);
    return -1;
}

int twids_platform_drop(const struct twids_conn_info *c,
                        char *err, size_t errlen)
{
    (void)c;
    twids_strlcpy(err, "connection dropping unsupported on this platform",
                  errlen);
    return -1;
}

const char *twids_platform_name(void)
{
    return "unix";
}

#endif

#endif /* !TWIDS_OS_WINDOWS */
