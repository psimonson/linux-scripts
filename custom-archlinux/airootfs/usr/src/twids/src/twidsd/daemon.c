/*
 * TWIDS - daemon core: listeners, client sessions, lifecycle.
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#include "daemon_int.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef TWIDS_OS_WINDOWS
# include <signal.h>
#else
# include <signal.h>
# include <unistd.h>
#endif

static volatile int g_stop = 0;
static struct twids_daemon * volatile g_active = NULL;

void twidsd_request_stop(void)
{
    g_stop = 1;
    if (g_active != NULL) {
        g_active->running = 0;
    }
}

int twidsd_stop_requested(void)
{
    return g_stop != 0;
}

int twidsd_is_running(void)
{
    return g_active != NULL;
}

void twidsd_reset_stop(void)
{
    g_stop = 0;
}

#ifdef TWIDS_OS_WINDOWS
static void wake_listener(struct twids_daemon *d);

static BOOL WINAPI twids_ctrl_handler(DWORD type)
{
    (void)type;
    twidsd_request_stop();
    if (g_active != NULL) {
        wake_listener(g_active);
    }
    return TRUE;
}

void twidsd_install_signal_handlers(void)
{
    SetConsoleCtrlHandler(twids_ctrl_handler, TRUE);
}
#else
static void twids_sig_handler(int sig)
{
    (void)sig;
    g_stop = 1;
    if (g_active != NULL) {
        g_active->running = 0;
    }
}

void twidsd_install_signal_handlers(void)
{
    struct sigaction sa;

    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = twids_sig_handler;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGHUP, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);
    signal(SIGCHLD, SIG_IGN);
}
#endif

int twidsd_write_pidfile(const char *path, char *err, size_t errlen)
{
    FILE *fp;

    if (path == NULL || path[0] == '\0') {
        return 0;
    }
    fp = fopen(path, "w");
    if (fp == NULL) {
        twids_snprintf(err, errlen, "cannot write pidfile %s: %s", path,
                       strerror(errno));
        return -1;
    }
    fprintf(fp, "%ld\n", twids_getpid());
    fclose(fp);
    return 0;
}

void twidsd_remove_pidfile(const char *path)
{
    if (path != NULL && path[0] != '\0') {
        remove(path);
    }
}

struct client_arg {
    struct twids_daemon *d;
    twids_conn_t *conn;
};

static void client_release(struct twids_daemon *d)
{
    twids_mutex_lock(&d->lock);
    if (d->client_count > 0) {
        d->client_count--;
    }
    twids_mutex_unlock(&d->lock);
}

static int send_welcome(struct twids_daemon *d, twids_conn_t *conn,
                        twids_u32 seq, int status, const char *text)
{
    struct twids_buf b;
    struct twids_frame f;
    int rc;

    twids_buf_init(&b);
    if (status == TWIDS_OK) {
        twids_buf_append_kv(&b, "daemon", "twidsd");
        twids_buf_append_kv(&b, "version", "%s", twids_version());
        twids_buf_append_kv(&b, "platform", "%s", twids_platform_name());
        twids_buf_append_kv(&b, "mode", "%s", d->cfg.mode);
        twids_buf_append_kv(&b, "protocol", "1");
    } else {
        twids_buf_append(&b, text != NULL ? text : "denied");
        twids_buf_append(&b, "\n");
    }
    twids_frame_init(&f);
    f.type = TWIDS_FRAME_WELCOME;
    f.flags = (unsigned short)status;
    f.seq = seq;
    f.length = (twids_u32)b.len;
    f.payload = b.data;
    rc = twids_frame_write(conn, &f, 2000);
    twids_buf_free(&b);
    return rc;
}

static void wake_listener(struct twids_daemon *d)
{
    twids_conn_t *c;
    char err[128];

    c = twids_conn_connect(d->cfg.socket_path, 100, err, sizeof(err));
    if (c != NULL) {
        twids_conn_close(c);
    }
}

static void *client_thread(void *arg)
{
    struct client_arg *ca = (struct client_arg *)arg;
    struct twids_daemon *d = ca->d;
    twids_conn_t *conn = ca->conn;
    struct twids_frame f;
    struct twids_frame hello;
    int authenticated = 0;

    free(ca);

    if (twids_frame_read(conn, &hello, 5000) != 0) {
        goto done;
    }
    if (hello.type != TWIDS_FRAME_HELLO) {
        twids_frame_free(&hello);
        goto done;
    }
    authenticated = 1;
    twids_frame_free(&hello);
    if (send_welcome(d, conn, 1, TWIDS_OK, NULL) != 0) {
        goto done;
    }

    for (;;) {
        if (twids_frame_read(conn, &f, 60000) != 0) {
            break;
        }
        if (f.type == TWIDS_FRAME_REQUEST) {
            char *tokens[TWIDS_MAX_TOKENS];
            int nt;
            struct twids_buf out;
            struct twids_frame resp;
            int stop_after = 0;
            int status;

            nt = twids_tokens_split(f.payload, (size_t)f.length, tokens,
                                    TWIDS_MAX_TOKENS);
            twids_buf_init(&out);
            status = TWIDS_BADREQ;
            if (nt > 0) {
                twids_mutex_lock(&d->lock);
                d->stat_requests++;
                twids_mutex_unlock(&d->lock);
                status = twidsd_dispatch(d, nt, tokens, &out, &stop_after);
            } else {
                twids_buf_append(&out, "empty request\n");
            }
            twids_frame_init(&resp);
            resp.type = TWIDS_FRAME_RESPONSE;
            resp.flags = (unsigned short)status;
            resp.seq = f.seq;
            resp.length = (twids_u32)out.len;
            resp.payload = out.data;
            twids_frame_write(conn, &resp, 5000);
            twids_buf_free(&out);
            twids_frame_free(&f);
            if (stop_after) {
                d->running = 0;
                wake_listener(d);
                break;
            }
        } else if (f.type == TWIDS_FRAME_EVENT) {
            twids_mutex_lock(&d->lock);
            d->stat_hook_events++;
            twids_mutex_unlock(&d->lock);
            if (f.payload != NULL) {
                twidsd_handle_hook_event(d, f.payload);
            }
            twids_frame_free(&f);
        } else if (f.type == TWIDS_FRAME_BYE) {
            twids_frame_free(&f);
            break;
        } else {
            twids_frame_free(&f);
            break;
        }
    }

done:
    (void)authenticated;
    twids_conn_close(conn);
    client_release(d);
    return NULL;
}

static void log_policy_summary(struct twids_daemon *d)
{
    twids_log(TWIDS_LOG_INFO, "mode=%s enforce=%d auto_drop=%d interval=%dms",
              d->cfg.mode, d->cfg.enforce, d->cfg.auto_drop,
              d->cfg.interval_ms);
    twids_log(TWIDS_LOG_INFO, "allow_cidrs=[%s] protect_ports=[%s] "
              "drop_ports=[%s]", d->cfg.allow_cidrs, d->cfg.protect_ports,
              d->cfg.drop_ports);
    twids_log(TWIDS_LOG_INFO, "allow_exec=[%s] deny_exec=[%s]",
              d->cfg.allow_exec, d->cfg.deny_exec);
}

static int init_daemon(struct twids_daemon *d, struct twids_config *cfg)
{
    char err[256];

    memset(d, 0, sizeof(*d));
    d->cfg = *cfg;
    if (twids_mutex_init(&d->lock) != 0) {
        return -1;
    }
    if (twids_policy_build(&d->policy, &d->cfg, err, sizeof(err)) != 0) {
        twids_log(TWIDS_LOG_ERROR, "policy: %s", err);
        twids_mutex_destroy(&d->lock);
        return -1;
    }
    if (twids_eventlog_init(&d->events, d->cfg.history) != 0) {
        twids_log(TWIDS_LOG_ERROR, "cannot allocate event history");
        twids_mutex_destroy(&d->lock);
        return -1;
    }
    if (twids_conntable_init(&d->conns, d->cfg.max_conns) != 0) {
        twids_log(TWIDS_LOG_ERROR, "cannot allocate connection table");
        twids_eventlog_free(&d->events);
        twids_mutex_destroy(&d->lock);
        return -1;
    }
    return 0;
}

static void cleanup_daemon(struct twids_daemon *d)
{
    if (d->listener != NULL) {
        twids_listener_close(d->listener);
        d->listener = NULL;
    }
    twids_conntable_free(&d->conns);
    twids_eventlog_free(&d->events);
    twids_mutex_destroy(&d->lock);
}

int twidsd_serve(struct twids_config *cfg, int write_pid)
{
    struct twids_daemon d;
    twids_thread_t watcher;
    int watcher_started = 0;
    char err[256];
    char hookerr[256];
    int rc;

    twidsd_reset_stop();
    if (init_daemon(&d, cfg) != 0) {
        return 1;
    }
    g_active = &d;
    d.running = 1;
    d.started_ms = twids_now_ms();
    d.started_sec = twids_now_sec();

    log_policy_summary(&d);
    twids_log(TWIDS_LOG_INFO, "hook engine: %s, library: %s",
              twids_hook_engine_name(), d.cfg.hook_library);
    if (twids_hook_self_test(hookerr, sizeof(hookerr)) == 0) {
        twids_log(TWIDS_LOG_INFO, "GOT self-test passed (%s)",
                  twids_hook_engine_name());
    } else {
        twids_log(TWIDS_LOG_WARN, "GOT self-test failed: %s", hookerr);
    }

    twidsd_install_signal_handlers();

    d.listener = twids_listener_open(d.cfg.socket_path, err, sizeof(err));
    if (d.listener == NULL) {
        twids_log(TWIDS_LOG_ERROR, "cannot listen on %s: %s",
                  d.cfg.socket_path, err);
        cleanup_daemon(&d);
        g_active = NULL;
        return 1;
    }
    twids_log(TWIDS_LOG_INFO, "listening on %s", d.cfg.socket_path);

    if (write_pid && d.cfg.pidfile[0] != '\0') {
        if (twidsd_write_pidfile(d.cfg.pidfile, err, sizeof(err)) != 0) {
            twids_log(TWIDS_LOG_WARN, "%s", err);
        }
    }

    twids_eventlog_add(&d.events, TWIDS_EV_DAEMON, twids_getpid(), 0,
                       twids_getuid(), "twidsd", "event=started socket=%s mode=%s",
                       d.cfg.socket_path, d.cfg.mode);

    if (d.cfg.watch_conns) {
        if (twids_thread_create(&watcher, twidsd_watch_entry, &d) == 0) {
            watcher_started = 1;
        } else {
            twids_log(TWIDS_LOG_WARN, "cannot start connection watcher");
        }
    }

    while (!g_stop && d.running) {
        twids_conn_t *conn;
        long uid;
        int allowed;

        conn = twids_listener_accept(d.listener, 500);
        if (conn == NULL) {
            continue;
        }
        if (!d.running) {
            twids_conn_close(conn);
            break;
        }
        uid = twids_conn_peer_uid(conn);
        allowed = (uid == 0 || uid == twids_getuid());
        if (!allowed) {
            twids_log(TWIDS_LOG_WARN,
                      "rejected IPC client uid=%ld (daemon uid=%ld)",
                      uid, twids_getuid());
            twids_conn_close(conn);
            continue;
        }
        {
            struct client_arg *ca;
            twids_thread_t th;
            int busy;

            twids_mutex_lock(&d.lock);
            busy = d.client_count >= 32;
            if (!busy) {
                d.client_count++;
            }
            twids_mutex_unlock(&d.lock);
            if (busy) {
                twids_conn_close(conn);
                continue;
            }
            ca = (struct client_arg *)malloc(sizeof(*ca));
            if (ca == NULL) {
                client_release(&d);
                twids_conn_close(conn);
                continue;
            }
            ca->d = &d;
            ca->conn = conn;
            if (twids_thread_create(&th, client_thread, ca) != 0) {
                free(ca);
                client_release(&d);
                twids_conn_close(conn);
                continue;
            }
            twids_thread_detach(th);
        }
    }

    d.running = 0;
    twids_log(TWIDS_LOG_INFO, "shutting down");
    {
        int waited = 0;
        int count;
        for (;;) {
            twids_mutex_lock(&d.lock);
            count = d.client_count;
            twids_mutex_unlock(&d.lock);
            if (count == 0 || waited >= 3000) {
                break;
            }
            twids_sleep_ms(20);
            waited += 20;
        }
    }
    if (d.listener != NULL) {
        twids_listener_close(d.listener);
        d.listener = NULL;
    }
    if (watcher_started) {
        rc = twids_thread_join(watcher);
        (void)rc;
    }
    if (write_pid) {
        twidsd_remove_pidfile(d.cfg.pidfile);
    }
    twids_log(TWIDS_LOG_INFO, "stopped");
    cleanup_daemon(&d);
    g_active = NULL;
    return 0;
}
