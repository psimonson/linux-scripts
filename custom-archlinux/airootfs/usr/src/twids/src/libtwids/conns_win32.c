/*
 * TWIDS - Windows connection enumeration (GetExtendedTcpTable) and
 * connection teardown (SetTcpEntry).
 *
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#include "twids/conns.h"

#ifdef TWIDS_OS_WINDOWS

#include <iphlpapi.h>
#include <stdlib.h>
#include <string.h>

static int win_state(DWORD st)
{
    switch (st) {
    case MIB_TCP_STATE_ESTAB:      return TWIDS_TCP_ESTABLISHED;
    case MIB_TCP_STATE_SYN_SENT:   return TWIDS_TCP_SYN_SENT;
    case MIB_TCP_STATE_SYN_RCVD:   return TWIDS_TCP_SYN_RECV;
    case MIB_TCP_STATE_FIN_WAIT1:  return TWIDS_TCP_FIN_WAIT1;
    case MIB_TCP_STATE_FIN_WAIT2:  return TWIDS_TCP_FIN_WAIT2;
    case MIB_TCP_STATE_TIME_WAIT:  return TWIDS_TCP_TIME_WAIT;
    case MIB_TCP_STATE_CLOSED:     return TWIDS_TCP_CLOSE;
    case MIB_TCP_STATE_CLOSE_WAIT: return TWIDS_TCP_CLOSE_WAIT;
    case MIB_TCP_STATE_LAST_ACK:   return TWIDS_TCP_LAST_ACK;
    case MIB_TCP_STATE_LISTEN:     return TWIDS_TCP_LISTEN;
    case MIB_TCP_STATE_CLOSING:    return TWIDS_TCP_CLOSING;
    default:                       return TWIDS_TCP_UNKNOWN;
    }
}

static void fill_common(struct twids_conn_info *c, DWORD pid)
{
    c->proto = 6;
    c->last_seen = twids_now_sec();
    c->pid = (long)pid;
    if (pid != 0) {
        twids_get_comm((long)pid, c->comm, sizeof(c->comm));
    } else {
        twids_strlcpy(c->comm, "?", sizeof(c->comm));
    }
    c->uid = 0;
}

int twids_platform_scan(struct twids_conn_info *out, int max,
                        char *err, size_t errlen)
{
    DWORD size = 0;
    DWORD rc;
    void *buf;
    int count = 0;

    rc = GetExtendedTcpTable(NULL, &size, FALSE, AF_INET,
                             TCP_TABLE_OWNER_PID_ALL, 0);
    if (rc != ERROR_INSUFFICIENT_BUFFER && rc != ERROR_SUCCESS) {
        twids_snprintf(err, errlen, "GetExtendedTcpTable: %lu",
                       (unsigned long)rc);
        return -1;
    }
    if (size > 0) {
        PMIB_TCPTABLE_OWNER_PID table;
        DWORD i;
        buf = malloc(size);
        if (buf == NULL) {
            twids_strlcpy(err, "out of memory", errlen);
            return -1;
        }
        rc = GetExtendedTcpTable(buf, &size, FALSE, AF_INET,
                                 TCP_TABLE_OWNER_PID_ALL, 0);
        if (rc == ERROR_SUCCESS) {
            table = (PMIB_TCPTABLE_OWNER_PID)buf;
            for (i = 0; i < table->dwNumEntries && count < max; i++) {
                PMIB_TCPROW_OWNER_PID row = &table->table[i];
                struct twids_conn_info *c = &out[count];
                if (row->dwRemoteAddr == 0 || row->dwRemotePort == 0) {
                    continue;
                }
                if (row->dwState == MIB_TCP_STATE_LISTEN ||
                    row->dwState == MIB_TCP_STATE_DELETE_TCB) {
                    continue;
                }
                memset(c, 0, sizeof(*c));
                c->family = 4;
                c->state = win_state(row->dwState);
                memcpy(c->laddr, &row->dwLocalAddr, 4);
                memcpy(c->raddr, &row->dwRemoteAddr, 4);
                c->lport = ntohs((u_short)row->dwLocalPort);
                c->rport = ntohs((u_short)row->dwRemotePort);
                fill_common(c, row->dwOwningPid);
                count++;
            }
        }
        free(buf);
    }

    size = 0;
    rc = GetExtendedTcpTable(NULL, &size, FALSE, AF_INET6,
                             TCP_TABLE_OWNER_PID_ALL, 0);
    if (rc == ERROR_INSUFFICIENT_BUFFER && size > 0) {
        PMIB_TCP6TABLE_OWNER_PID table;
        DWORD i;
        buf = malloc(size);
        if (buf == NULL) {
            return count;
        }
        rc = GetExtendedTcpTable(buf, &size, FALSE, AF_INET6,
                                 TCP_TABLE_OWNER_PID_ALL, 0);
        if (rc == ERROR_SUCCESS) {
            table = (PMIB_TCP6TABLE_OWNER_PID)buf;
            for (i = 0; i < table->dwNumEntries && count < max; i++) {
                PMIB_TCP6ROW_OWNER_PID row = &table->table[i];
                struct twids_conn_info *c = &out[count];
                if (row->dwState == MIB_TCP_STATE_LISTEN ||
                    row->dwState == MIB_TCP_STATE_DELETE_TCB) {
                    continue;
                }
                if (row->dwRemotePort == 0) {
                    continue;
                }
                memset(c, 0, sizeof(*c));
                c->family = 6;
                c->state = win_state(row->dwState);
                memcpy(c->laddr, row->ucLocalAddr, 16);
                memcpy(c->raddr, row->ucRemoteAddr, 16);
                c->lport = ntohs((u_short)row->dwLocalPort);
                c->rport = ntohs((u_short)row->dwRemotePort);
                fill_common(c, row->dwOwningPid);
                count++;
            }
        }
        free(buf);
    }
    return count;
}

int twids_platform_drop(const struct twids_conn_info *c,
                        char *err, size_t errlen)
{
    MIB_TCPROW row;
    DWORD rc;

    if (c->family != 4) {
        twids_strlcpy(err, "SetTcpEntry only supports IPv4 connections",
                      errlen);
        return -1;
    }
    memset(&row, 0, sizeof(row));
    row.dwState = MIB_TCP_STATE_DELETE_TCB;
    memcpy(&row.dwLocalAddr, c->laddr, 4);
    memcpy(&row.dwRemoteAddr, c->raddr, 4);
    row.dwLocalPort = (DWORD)htons(c->lport);
    row.dwRemotePort = (DWORD)htons(c->rport);
    rc = SetTcpEntry(&row);
    if (rc != NO_ERROR) {
        twids_snprintf(err, errlen, "SetTcpEntry failed: %lu (admin required)",
                       (unsigned long)rc);
        return -1;
    }
    return 0;
}

const char *twids_platform_name(void)
{
    return "windows";
}

#endif /* TWIDS_OS_WINDOWS */
