/*
 * TWIDS - human friendly output for twidsctl.
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#include "output.h"
#include "twids/protocol.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static void kv(const char *body, const char *key, char *out, size_t outlen,
               const char *def)
{
    if (twids_kv_get(body, key, out, outlen) != 0) {
        twids_strlcpy(out, def, outlen);
    }
}

static void fmt_uptime(unsigned long sec, char *out, size_t outlen)
{
    unsigned long d = sec / 86400UL;
    unsigned long h = (sec % 86400UL) / 3600UL;
    unsigned long m = (sec % 3600UL) / 60UL;
    unsigned long s = sec % 60UL;

    if (d > 0) {
        twids_snprintf(out, outlen, "%lud %02lu:%02lu:%02lu", d, h, m, s);
    } else {
        twids_snprintf(out, outlen, "%02lu:%02lu:%02lu", h, m, s);
    }
}

void twids_print_status(const char *body)
{
    char version[64], platform[32], engine[64], pid[32], uid[32];
    char uptime[64], upfmt[64], mode[32], enforce[16], autodrop[16];
    char interval[32], socket[512], config[512], watch_exec[8], watch_gui[8];
    char watch_conns[8], hooks_installed[8], hooklib[512];
    char events_buf[32], conns_tracked[32], clients[32], requests[32];
    char hook_events[32], execs[32], execs_denied[32], gui[32], forks[32];
    char exits[32], conns_denied[32], conns_dropped[32], errors[32];
    char allow_cidrs[1024], protect_ports[256], drop_ports[256];
    char allow_exec[1024], deny_exec[1024];

    kv(body, "version", version, sizeof(version), "?");
    kv(body, "platform", platform, sizeof(platform), "?");
    kv(body, "hook_engine", engine, sizeof(engine), "?");
    kv(body, "pid", pid, sizeof(pid), "?");
    kv(body, "uid", uid, sizeof(uid), "?");
    kv(body, "uptime_sec", uptime, sizeof(uptime), "0");
    kv(body, "mode", mode, sizeof(mode), "?");
    kv(body, "enforce", enforce, sizeof(enforce), "0");
    kv(body, "auto_drop", autodrop, sizeof(autodrop), "0");
    kv(body, "interval_ms", interval, sizeof(interval), "?");
    kv(body, "socket", socket, sizeof(socket), "?");
    kv(body, "config", config, sizeof(config), "?");
    kv(body, "watch_exec", watch_exec, sizeof(watch_exec), "0");
    kv(body, "watch_gui", watch_gui, sizeof(watch_gui), "0");
    kv(body, "watch_conns", watch_conns, sizeof(watch_conns), "0");
    kv(body, "hooks_installed", hooks_installed, sizeof(hooks_installed), "0");
    kv(body, "hook_library", hooklib, sizeof(hooklib), "?");
    kv(body, "events_buffered", events_buf, sizeof(events_buf), "0");
    kv(body, "connections_tracked", conns_tracked, sizeof(conns_tracked), "0");
    kv(body, "clients", clients, sizeof(clients), "0");
    kv(body, "requests", requests, sizeof(requests), "0");
    kv(body, "hook_events", hook_events, sizeof(hook_events), "0");
    kv(body, "execs_seen", execs, sizeof(execs), "0");
    kv(body, "execs_denied", execs_denied, sizeof(execs_denied), "0");
    kv(body, "gui_events", gui, sizeof(gui), "0");
    kv(body, "forks", forks, sizeof(forks), "0");
    kv(body, "exits", exits, sizeof(exits), "0");
    kv(body, "conns_denied", conns_denied, sizeof(conns_denied), "0");
    kv(body, "conns_dropped", conns_dropped, sizeof(conns_dropped), "0");
    kv(body, "errors", errors, sizeof(errors), "0");
    kv(body, "policy_allow_cidrs", allow_cidrs, sizeof(allow_cidrs), "");
    kv(body, "policy_protect_ports", protect_ports, sizeof(protect_ports), "");
    kv(body, "policy_drop_ports", drop_ports, sizeof(drop_ports), "");
    kv(body, "policy_allow_exec", allow_exec, sizeof(allow_exec), "");
    kv(body, "policy_deny_exec", deny_exec, sizeof(deny_exec), "");

    fmt_uptime((unsigned long)strtoul(uptime, NULL, 10), upfmt, sizeof(upfmt));
    printf("TWIDS - Trip Wire Intrusion Detect System\n");
    printf("  daemon        twidsd %s (%s, %s)\n", version, platform, engine);
    printf("  pid / uid     %s / %s\n", pid, uid);
    printf("  uptime        %s\n", upfmt);
    printf("  mode          %s (enforce=%s auto_drop=%s interval=%sms)\n",
           mode, enforce, autodrop, interval);
    printf("  endpoint      %s\n", socket);
    printf("  config        %s\n", config);
    printf("  hook library  %s [%s]\n", hooklib,
           strcmp(hooks_installed, "1") == 0 ? "system-wide" : "preload / launch only");
    printf("  watchers      exec=%s gui=%s conns=%s\n",
           watch_exec, watch_gui, watch_conns);
    printf("  scanners      execs=%s denied=%s gui=%s forks=%s exits=%s\n",
           execs, execs_denied, gui, forks, exits);
    printf("  connections   tracked=%s flagged/denied=%s dropped=%s\n",
           conns_tracked, conns_denied, conns_dropped);
    printf("  events        buffered=%s requests=%s hook_events=%s clients=%s\n",
           events_buf, requests, hook_events, clients);
    printf("  errors        %s\n", errors);
    printf("  policy\n");
    printf("    allow_cidrs   %s\n", allow_cidrs);
    printf("    protect_ports %s\n", protect_ports);
    printf("    drop_ports    %s\n", drop_ports);
    printf("    allow_exec    %s\n", allow_exec[0] ? allow_exec : "(any)");
    printf("    deny_exec     %s\n", deny_exec[0] ? deny_exec : "(none)");
}

static void print_event_line(const char *line)
{
    unsigned long seq = 0;
    unsigned long t = 0;
    char type[32];
    long pid = 0;
    long ppid = 0;
    long uid = 0;
    char comm[TWIDS_COMM_MAX];
    const char *detail;
    const char *cm;
    time_t tt;
    struct tm tmv;
    char stamp[32];

    if (sscanf(line, "seq=%lu time=%lu type=%31s pid=%ld ppid=%ld uid=%ld comm=%31s",
               &seq, &t, type, &pid, &ppid, &uid, comm) != 7) {
        printf("%s\n", line);
        return;
    }
    cm = strstr(line, " comm=");
    detail = "";
    if (cm != NULL) {
        detail = cm + 6 + strlen(comm);
        while (*detail == ' ') {
            detail++;
        }
    }
    tt = (time_t)t;
#if defined(_WIN32)
    {
        struct tm *tmp = localtime(&tt);
        if (tmp != NULL) {
            tmv = *tmp;
        } else {
            memset(&tmv, 0, sizeof(tmv));
        }
    }
#else
    if (localtime_r(&tt, &tmv) == NULL) {
        memset(&tmv, 0, sizeof(tmv));
    }
#endif
    strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", &tmv);
    printf("%s #%-5lu %-10s pid=%-6ld comm=%-15s %s\n",
           stamp, seq, type, pid, comm, detail);
}

void twids_print_events(const char *body)
{
    char line[1200];
    const char *p = body;

    while (*p != '\0') {
        const char *nl = strchr(p, '\n');
        size_t n = nl != NULL ? (size_t)(nl - p) : strlen(p);
        if (n >= sizeof(line)) {
            n = sizeof(line) - 1;
        }
        memcpy(line, p, n);
        line[n] = '\0';
        if (strncmp(line, "next=", 5) != 0 && line[0] != '\0') {
            print_event_line(line);
        }
        if (nl == NULL) {
            break;
        }
        p = nl + 1;
    }
    fflush(stdout);
}

void twids_print_conns(const char *body)
{
    char line[600];
    const char *p = body;

    while (*p != '\0') {
        const char *nl = strchr(p, '\n');
        size_t n = nl != NULL ? (size_t)(nl - p) : strlen(p);
        if (n >= sizeof(line)) {
            n = sizeof(line) - 1;
        }
        memcpy(line, p, n);
        line[n] = '\0';
        if (strncmp(line, "connections=", 12) == 0) {
            printf("Tracked connections: %s\n", line + 12);
        } else {
            printf("%s\n", line);
        }
        if (nl == NULL) {
            break;
        }
        p = nl + 1;
    }
}

void twids_print_policy(const char *body)
{
    char line[1200];
    const char *p = body;

    printf("Active policy (daemon defaults shown for reference):\n");
    while (*p != '\0') {
        const char *nl = strchr(p, '\n');
        size_t n = nl != NULL ? (size_t)(nl - p) : strlen(p);
        if (n >= sizeof(line)) {
            n = sizeof(line) - 1;
        }
        memcpy(line, p, n);
        line[n] = '\0';
        if (line[0] != '\0' && strcmp(line, "config_path=") != 0) {
            printf("  %s\n", line);
        }
        if (nl == NULL) {
            break;
        }
        p = nl + 1;
    }
}

void twids_print_hooks(const char *body)
{
    char line[1200];
    const char *p = body;

    while (*p != '\0') {
        const char *nl = strchr(p, '\n');
        size_t n = nl != NULL ? (size_t)(nl - p) : strlen(p);
        if (n >= sizeof(line)) {
            n = sizeof(line) - 1;
        }
        memcpy(line, p, n);
        line[n] = '\0';
        if (line[0] != '\0') {
            char *eq = strchr(line, '=');
            if (eq != NULL) {
                *eq = '\0';
                printf("  %-22s %s\n", line, eq + 1);
            } else {
                printf("  %s\n", line);
            }
        }
        if (nl == NULL) {
            break;
        }
        p = nl + 1;
    }
}

void twids_print_raw(const char *body)
{
    if (body != NULL && body[0] != '\0') {
        fputs(body, stdout);
        if (body[strlen(body) - 1] != '\n') {
            fputc('\n', stdout);
        }
    }
}
