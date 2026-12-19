/*
 * TWIDS - twidsctl control client.
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#include "output.h"
#include "twids.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(TWIDS_OS_WINDOWS)
# include <signal.h>
static volatile int g_watch_stop = 0;
static BOOL WINAPI ctl_ctrl_handler(DWORD type)
{
    (void)type;
    g_watch_stop = 1;
    return TRUE;
}
static void install_watch_signals(void)
{
    SetConsoleCtrlHandler(ctl_ctrl_handler, TRUE);
}
#else
# include <signal.h>
static volatile sig_atomic_t g_watch_stop = 0;
static void ctl_sig_handler(int sig)
{
    (void)sig;
    g_watch_stop = 1;
}
static void install_watch_signals(void)
{
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = ctl_sig_handler;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
}
#endif

static void usage(FILE *fp)
{
    fprintf(fp,
        "twidsctl %s - control the TWIDS daemon\n"
        "\n"
        "Usage: twidsctl [options] <command> [args...]\n"
        "Options:\n"
        "  -s, --socket PATH   daemon IPC endpoint (default $TWIDS_SOCKET or %s)\n"
        "  -t, --timeout MS    request timeout in milliseconds (default 4000)\n"
        "  -h, --help          this help\n"
        "      --version       show client version\n"
        "\n"
        "Commands:\n",
        twids_version(), TWIDS_DEFAULT_SOCKET);
    fprintf(fp,
        "  status                     daemon status and counters\n"
        "  ping                       liveness check\n"
        "  version                    daemon version and hook engine\n"
        "  watch                      stream daemon events (Ctrl-C to stop)\n"
        "  events [count]             show recent events\n"
        "  cursor                     show latest event sequence number\n"
        "  conns                      list tracked connections\n"
        "  drop <id|all>              tear down connections\n");
    fprintf(fp,
        "  policy                     show active configuration\n"
        "  policy-set <key> <value>   change a setting at run time\n"
        "  policy-save                persist current settings to the config file\n"
        "  reload                     reload the configuration file\n"
        "  launch <program> [args]    run a program with the hook library\n"
        "  protect <pid>              inject hook library into a process (Windows)\n");
    fprintf(fp,
        "  hooks                      show hook engine / library information\n"
        "  install-hooks              deploy hooks system-wide (root/admin)\n"
        "  uninstall-hooks            remove system-wide hooks\n"
        "  check-exec <path> ...      ask the daemon for an exec verdict\n"
        "  shutdown                   stop the daemon\n"
        "\n"
        "Exit status equals the protocol status: 0 ok, 1 error, 2 denied,\n"
        "3 bad request, 4 not found.\n");
}

static int status_exit(int status)
{
    if (status < 0 || status > 4) {
        return 1;
    }
    return status;
}

static int watch_loop(const char *sock, int timeout)
{
    twids_client_t cl;
    int connected = 0;
    int first = 1;
    unsigned long seq = 0;
    char err[256];

    memset(&cl, 0, sizeof(cl));
    install_watch_signals();

    while (!g_watch_stop) {
        if (!connected) {
            if (twids_client_open(&cl, sock, timeout, err, sizeof(err)) != 0) {
                if (first) {
                    fprintf(stderr, "twidsctl: cannot connect to %s: %s\n",
                            sock, err);
                    return 1;
                }
                twids_sleep_ms(500);
                continue;
            }
            connected = 1;
            first = 0;
            {
                char *cargv[1];
                struct twids_frame r;
                cargv[0] = (char *)"cursor";
                if (twids_client_request(&cl, 1, cargv, &r, timeout,
                                         err, sizeof(err)) != 0) {
                    twids_client_close(&cl);
                    connected = 0;
                    twids_sleep_ms(300);
                    continue;
                }
                if (r.payload != NULL && strncmp(r.payload, "seq=", 4) == 0) {
                    seq = (unsigned long)strtoul(r.payload + 4, NULL, 10);
                }
                twids_frame_free(&r);
            }
            printf("Watching %s - Ctrl-C to stop\n", sock);
            fflush(stdout);
        }
        {
            char seqbuf[32];
            char *eargv[4];
            struct twids_frame r;
            const char *body;
            const char *nl;
            const char *evbody;
            unsigned long next = seq;

            twids_snprintf(seqbuf, sizeof(seqbuf), "%lu", seq);
            eargv[0] = (char *)"events-since";
            eargv[1] = seqbuf;
            eargv[2] = (char *)"200";
            if (twids_client_request(&cl, 3, eargv, &r, timeout,
                                     err, sizeof(err)) != 0) {
                twids_client_close(&cl);
                connected = 0;
                continue;
            }
            body = r.payload != NULL ? r.payload : "";
            nl = strchr(body, '\n');
            if (strncmp(body, "next=", 5) == 0) {
                next = (unsigned long)strtoul(body + 5, NULL, 10);
            }
            evbody = nl != NULL ? nl + 1 : "";
            if (*evbody != '\0') {
                twids_print_events(evbody);
            }
            if (next > seq) {
                seq = next;
            }
            twids_frame_free(&r);
            if (*evbody == '\0') {
                twids_sleep_ms(250);
            }
        }
    }
    if (connected) {
        twids_client_close(&cl);
    }
    return 0;
}

int main(int argc, char **argv)
{
    const char *sock;
    int timeout = 4000;
    const char *cmd;
    int cmd_index;
    int reqc;
    char **reqv;
    char err[256];
    struct twids_frame resp;
    int status;
    int i;

    sock = getenv("TWIDS_SOCKET");
    if (sock == NULL || sock[0] == '\0') {
        sock = TWIDS_DEFAULT_SOCKET;
    }
    i = 1;
    while (i < argc && argv[i][0] == '-') {
        if (strcmp(argv[i], "-s") == 0 || strcmp(argv[i], "--socket") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "twidsctl: %s needs an argument\n", argv[i]);
                return 2;
            }
            sock = argv[++i];
        } else if (strncmp(argv[i], "--socket=", 9) == 0) {
            sock = argv[i] + 9;
        } else if (strcmp(argv[i], "-t") == 0 || strcmp(argv[i], "--timeout") == 0) {
            long v;
            if (i + 1 >= argc || twids_parse_long(argv[i + 1], &v) != 0 ||
                v < 10) {
                fprintf(stderr, "twidsctl: bad timeout\n");
                return 2;
            }
            timeout = (int)v;
            i++;
        } else if (strncmp(argv[i], "--timeout=", 10) == 0) {
            long v;
            if (twids_parse_long(argv[i] + 10, &v) != 0 || v < 10) {
                fprintf(stderr, "twidsctl: bad timeout\n");
                return 2;
            }
            timeout = (int)v;
        } else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            usage(stdout);
            return 0;
        } else if (strcmp(argv[i], "--version") == 0) {
            printf("twidsctl %s\n", twids_version());
            return 0;
        } else if (strcmp(argv[i], "--") == 0) {
            i++;
            break;
        } else {
            fprintf(stderr, "twidsctl: unknown option '%s'\n", argv[i]);
            usage(stderr);
            return 2;
        }
        i++;
    }
    if (i >= argc) {
        usage(stderr);
        return 2;
    }
    cmd = argv[i];
    cmd_index = i;
    reqc = argc - cmd_index;
    reqv = &argv[cmd_index];

    if (strcmp(cmd, "help") == 0) {
        usage(stdout);
        return 0;
    }
    if (strcmp(cmd, "watch") == 0 || strcmp(cmd, "monitor") == 0) {
        return watch_loop(sock, timeout);
    }
    if (strcmp(cmd, "status") == 0 || strcmp(cmd, "ping") == 0 ||
        strcmp(cmd, "version") == 0 || strcmp(cmd, "events") == 0 ||
        strcmp(cmd, "events-since") == 0 || strcmp(cmd, "cursor") == 0 ||
        strcmp(cmd, "conns") == 0 || strcmp(cmd, "drop") == 0 ||
        strcmp(cmd, "policy") == 0 || strcmp(cmd, "policy-set") == 0 ||
        strcmp(cmd, "policy-save") == 0 || strcmp(cmd, "reload") == 0 ||
        strcmp(cmd, "launch") == 0 || strcmp(cmd, "protect") == 0 ||
        strcmp(cmd, "hooks") == 0 || strcmp(cmd, "install-hooks") == 0 ||
        strcmp(cmd, "uninstall-hooks") == 0 || strcmp(cmd, "check-exec") == 0 ||
        strcmp(cmd, "shutdown") == 0) {
        /* known commands */
    } else {
        fprintf(stderr, "twidsctl: unknown command '%s'\n", cmd);
        usage(stderr);
        return 2;
    }

    if ((strcmp(cmd, "policy-set") == 0 && reqc < 3) ||
        (strcmp(cmd, "drop") == 0 && reqc < 2) ||
        (strcmp(cmd, "launch") == 0 && reqc < 2) ||
        (strcmp(cmd, "protect") == 0 && reqc < 2) ||
        (strcmp(cmd, "check-exec") == 0 && reqc < 2) ||
        (strcmp(cmd, "events-since") == 0 && reqc < 2)) {
        fprintf(stderr, "twidsctl: '%s' is missing arguments (try --help)\n",
                cmd);
        return 2;
    }

    err[0] = '\0';
    if (twids_client_simple(sock, reqc, reqv, &resp, timeout, err,
                            sizeof(err)) != 0) {
        if (strcmp(cmd, "version") == 0) {
            printf("twidsctl %s\n", twids_version());
        }
        if (cmd[0] != '\0' && strcmp(cmd, "status") == 0) {
            fprintf(stderr, "twidsctl: cannot connect to %s: %s\n", sock, err);
            fprintf(stderr, "hint: is twidsd running? try 'twidsctl launch' "
                            "or check --socket\n");
        } else {
            fprintf(stderr, "twidsctl: %s\n", err);
        }
        return 1;
    }
    status = (int)resp.flags;
    {
        const char *body = resp.payload != NULL ? resp.payload : "";
        if (strcmp(cmd, "status") == 0 && status == TWIDS_OK) {
            twids_print_status(body);
        } else if (strcmp(cmd, "conns") == 0 && status == TWIDS_OK) {
            twids_print_conns(body);
        } else if ((strcmp(cmd, "events") == 0 ||
                    strcmp(cmd, "events-since") == 0) && status == TWIDS_OK) {
            twids_print_events(body);
        } else if (strcmp(cmd, "policy") == 0 && status == TWIDS_OK) {
            twids_print_policy(body);
        } else if (strcmp(cmd, "hooks") == 0 && status == TWIDS_OK) {
            twids_print_hooks(body);
        } else {
            twids_print_raw(body);
        }
        if (status != TWIDS_OK && body[0] != '\0') {
            fprintf(stderr, "twidsctl: daemon returned %s\n",
                    twids_status_name(status));
        }
    }
    twids_frame_free(&resp);
    return status_exit(status);
}
