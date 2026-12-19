/*
 * TWIDS - unit tests for the core library.
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#include "twids.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_failures = 0;
static int g_checks = 0;

#define CHECK(cond) check_impl((cond) != 0, #cond, __FILE__, __LINE__)

static int check_impl(int ok, const char *expr, const char *file, int line)
{
    g_checks++;
    if (!ok) {
        fprintf(stderr, "FAIL %s:%d: %s\n", file, line, expr);
        g_failures++;
    }
    return ok;
}

static void test_util(void)
{
    char buf[8];
    long v;
    char sane[] = "a\nb\tc";

    CHECK(twids_strlcpy(buf, "hello", sizeof(buf)) == 5);
    CHECK(strcmp(buf, "hello") == 0);
    CHECK(twids_strlcpy(buf, "0123456789", sizeof(buf)) == 10);
    CHECK(strcmp(buf, "0123456") == 0);
    CHECK(twids_strlcat(buf, "xy", sizeof(buf)) == 9);
    CHECK(strcmp(buf, "0123456") == 0);
    CHECK(twids_strlcpy(buf, "abc", sizeof(buf)) == 3);
    CHECK(twids_strlcat(buf, "de", sizeof(buf)) == 5);
    CHECK(strcmp(buf, "abcde") == 0);

    CHECK(twids_parse_long("12345", &v) == 0 && v == 12345);
    CHECK(twids_parse_long("-7", &v) == 0 && v == -7);
    CHECK(twids_parse_long("12x", &v) != 0);
    CHECK(twids_parse_long("", &v) != 0);

    CHECK(twids_parse_bool("yes") == 1);
    CHECK(twids_parse_bool("true") == 1);
    CHECK(twids_parse_bool("1") == 1);
    CHECK(twids_parse_bool("on") == 1);
    CHECK(twids_parse_bool("no") == 0);
    CHECK(twids_parse_bool("off") == 0);

    CHECK(twids_glob_match("*.so", "libfoo.so") == 1);
    CHECK(twids_glob_match("*.so", "libfoo.a") == 0);
    CHECK(twids_glob_match("/usr/bin/*", "/usr/bin/curl") == 1);
    CHECK(twids_glob_match("curl", "curl") == 1);
    CHECK(twids_glob_match("curl", "curly") == 0);
    CHECK(twids_glob_match("a?c", "abc") == 1);
    CHECK(twids_glob_match("a?c", "ac") == 0);

    twids_sanitize(sane);
    CHECK(strchr(sane, '\n') == NULL && strchr(sane, '\t') == NULL);
}

static void test_buf(void)
{
    struct twids_buf b;

    twids_buf_init(&b);
    twids_buf_append(&b, "one");
    twids_buf_append(&b, " two");
    twids_buf_appendf(&b, " %d", 3);
    twids_buf_append_kv(&b, "k", "v=%s", "x y");
    CHECK(strcmp(b.data, "one two 3k=v=x y\n") == 0);
    twids_buf_free(&b);
}

static void test_protocol(void)
{
    struct twids_frame f;
    struct twids_frame d;
    unsigned char hdr[TWIDS_PROTO_HEADER_LEN];
    char err[128];
    char payload[] = "status\0--socket\0/tmp/x";
    char *tokens[8];
    int n;
    struct twids_buf b;
    char out[64];

    twids_frame_init(&f);
    f.type = TWIDS_FRAME_REQUEST;
    f.flags = 0;
    f.seq = 4242;
    f.length = 3;
    f.payload = (char *)"abc";
    CHECK(twids_frame_encode(&f, hdr) == 0);
    CHECK(hdr[0] == 'T' && hdr[1] == 'W' && hdr[2] == 'I' && hdr[3] == 'D');
    twids_frame_init(&d);
    CHECK(twids_frame_decode(hdr, &d, err, sizeof(err)) == 0);
    CHECK(d.type == TWIDS_FRAME_REQUEST && d.seq == 4242 && d.length == 3);
    CHECK(d.payload == NULL);
    twids_frame_free(&d);

    n = twids_tokens_split(payload, sizeof(payload) - 1, tokens, 8);
    CHECK(n == 3);
    CHECK(strcmp(tokens[0], "status") == 0);
    CHECK(strcmp(tokens[2], "/tmp/x") == 0);

    twids_buf_init(&b);
    twids_kv_append(&b, "key", "line1\nline2");
    twids_kv_append(&b, "plain", "value");
    CHECK(twids_kv_get(b.data, "key", out, sizeof(out)) == 0);
    CHECK(strcmp(out, "line1\nline2") == 0);
    CHECK(twids_kv_get(b.data, "plain", out, sizeof(out)) == 0);
    CHECK(strcmp(out, "value") == 0);
    CHECK(twids_kv_get(b.data, "missing", out, sizeof(out)) != 0);
    twids_buf_free(&b);

    CHECK(strcmp(twids_status_name(TWIDS_OK), "ok") == 0);
    CHECK(strcmp(twids_status_name(TWIDS_DENIED), "denied") == 0);
}

static void test_config(void)
{
    struct twids_config c;
    struct twids_config d;
    char err[256];
    char path[128];
    struct twids_buf b;
#if !defined(TWIDS_OS_WINDOWS)
    FILE *fp;
#endif

    twids_config_defaults(&c);
    CHECK(strcmp(c.mode, "monitor") == 0);
    CHECK(c.enforce == 0);
    CHECK(twids_config_set(&c, "mode", "enforce", err, sizeof(err)) == 0);
    CHECK(c.enforce == 1);
    CHECK(twids_config_set(&c, "mode", "bogus", err, sizeof(err)) != 0);
    CHECK(twids_config_set(&c, "interval_ms", "100", err, sizeof(err)) == 0);
    CHECK(twids_config_set(&c, "interval_ms", "5", err, sizeof(err)) != 0);
    CHECK(twids_config_set(&c, "deny_exec", "/usr/bin/curl,*/nc", err,
                           sizeof(err)) == 0);
    CHECK(twids_config_set(&c, "nonesuch", "x", err, sizeof(err)) != 0);

    twids_buf_init(&b);
    twids_config_format(&c, &b);
    CHECK(strstr(b.data, "mode=enforce\n") != NULL);
    twids_buf_free(&b);

#if !defined(TWIDS_OS_WINDOWS)
    twids_snprintf(path, sizeof(path), "/tmp/twids-test-%ld.conf",
                   twids_getpid());
    remove(path);
    {
        struct twids_policy pol;
        CHECK(twids_policy_build(&pol, &c, err, sizeof(err)) == 0);
    }
    CHECK(twids_config_save(&c, path, err, sizeof(err)) == 0);
    fp = fopen(path, "r");
    CHECK(fp != NULL);
    if (fp != NULL) {
        fclose(fp);
    }
    twids_config_defaults(&d);
    CHECK(twids_config_load(&d, path, err, sizeof(err)) == 0);
    CHECK(strcmp(d.mode, "enforce") == 0);
    CHECK(strcmp(d.deny_exec, "/usr/bin/curl,*/nc") == 0);
    CHECK(d.interval_ms == 100);
    CHECK(strcmp(d.config_path, path) == 0);
    remove(path);
#endif
}

static void test_policy(void)
{
    struct twids_config c;
    struct twids_policy p;
    char err[256];
    char reason[128];
    unsigned char local[16];
    unsigned char remote[16];

    twids_config_defaults(&c);
    twids_strlcpy(c.mode, "enforce", sizeof(c.mode));
    c.enforce = 1;
    twids_strlcpy(c.deny_exec, "/usr/bin/curl,*/nc", sizeof(c.deny_exec));
    twids_strlcpy(c.allow_exec, "/usr/bin/*,/bin/*", sizeof(c.allow_exec));
    twids_strlcpy(c.drop_ports, "4444", sizeof(c.drop_ports));
    CHECK(twids_policy_build(&p, &c, err, sizeof(err)) == 0);
    CHECK(twids_policy_check_exec(&p, "/usr/bin/curl", "curl", reason,
                                  sizeof(reason)) == TWIDS_VERDICT_DENY);
    CHECK(twids_policy_check_exec(&p, "/usr/bin/nc", "nc", reason,
                                  sizeof(reason)) == TWIDS_VERDICT_DENY);
    CHECK(twids_policy_check_exec(&p, "/usr/bin/ls", "ls", reason,
                                  sizeof(reason)) == TWIDS_VERDICT_ALLOW);
    CHECK(twids_policy_check_exec(&p, "/tmp/evil", "evil", reason,
                                  sizeof(reason)) == TWIDS_VERDICT_DENY);

    /* 203.0.113.10 -> local port 22 is protected; loopback allowed */
    memset(local, 0, sizeof(local));
    memset(remote, 0, sizeof(remote));
    local[0] = 203; local[1] = 0; local[2] = 113; local[3] = 10;
    remote[0] = 203; remote[1] = 0; remote[2] = 113; remote[3] = 20;
    CHECK(twids_policy_check_conn(&p, 4, local, remote, 22, 40000, "sshd",
                                  reason, sizeof(reason)) ==
          TWIDS_VERDICT_DENY);
    memset(remote, 0, sizeof(remote));
    remote[0] = 127; remote[3] = 1;
    CHECK(twids_policy_check_conn(&p, 4, local, remote, 22, 40000, "sshd",
                                  reason, sizeof(reason)) ==
          TWIDS_VERDICT_ALLOW);
    memset(remote, 0, sizeof(remote));
    remote[0] = 203; remote[1] = 0; remote[2] = 113; remote[3] = 20;
    CHECK(twids_policy_check_conn(&p, 4, local, remote, 80, 4444, "nc",
                                  reason, sizeof(reason)) ==
          TWIDS_VERDICT_DENY);
}

static void test_eventlog(void)
{
    struct twids_eventlog l;
    struct twids_event evs[8];
    unsigned long cur;
    int n;

    CHECK(twids_eventlog_init(&l, 4) == 0);
    CHECK(twids_eventlog_add(&l, TWIDS_EV_DAEMON, 1, 0, 0, "init",
                             "event=start") == 0);
    CHECK(twids_eventlog_add(&l, TWIDS_EV_EXEC, 2, 1, 0, "sh",
                             "path=%s", "/bin/sh") == 0);
    CHECK(twids_eventlog_add(&l, TWIDS_EV_CONN_DENY, 3, 1, 0, "nc",
                             "port=%d", 4444) == 0);
    cur = twids_eventlog_cursor(&l);
    CHECK(cur == 3);
    CHECK(twids_eventlog_count(&l) == 3);
    n = twids_eventlog_since(&l, 1, evs, 8);
    CHECK(n == 2);
    CHECK(evs[0].seq == 2 && evs[0].type == TWIDS_EV_EXEC);
    CHECK(strcmp(evs[0].detail, "path=/bin/sh") == 0);
    CHECK(evs[1].seq == 3);
    n = twids_eventlog_since(&l, 3, evs, 8);
    CHECK(n == 0);

    /* force wrap-around: capacity 4 */
    CHECK(twids_eventlog_add(&l, TWIDS_EV_ALERT, 4, 1, 0, "x", "a") == 0);
    CHECK(twids_eventlog_add(&l, TWIDS_EV_ALERT, 5, 1, 0, "x", "b") == 0);
    CHECK(twids_eventlog_add(&l, TWIDS_EV_ALERT, 6, 1, 0, "x", "c") == 0);
    CHECK(twids_eventlog_count(&l) == 4);
    n = twids_eventlog_since(&l, 3, evs, 8);
    CHECK(n == 3);
    CHECK(evs[0].seq == 4 && evs[2].seq == 6);
    n = twids_eventlog_since(&l, 6, evs, 8);
    CHECK(n == 0);
    twids_eventlog_free(&l);
}

static void test_conns(void)
{
    struct twids_conntable t;
    struct twids_conn_info c;
    struct twids_conn_info out[8];
    unsigned long id = 0;
    int is_new = 0;
    int n;
    struct twids_buf b;

    CHECK(twids_conntable_init(&t, 8) == 0);
    memset(&c, 0, sizeof(c));
    c.family = 4;
    c.proto = 6;
    c.state = TWIDS_TCP_ESTABLISHED;
    c.laddr[0] = 10; c.laddr[3] = 1;
    c.raddr[0] = 10; c.raddr[3] = 2;
    c.lport = 22;
    c.rport = 55555;
    c.pid = 77;
    c.uid = 1000;
    twids_strlcpy(c.comm, "sshd", sizeof(c.comm));
    CHECK(twids_conntable_upsert(&t, &c, &id, &is_new) == 0);
    CHECK(is_new == 1 && id >= 1);
    CHECK(twids_conntable_upsert(&t, &c, &id, &is_new) == 0);
    CHECK(is_new == 0);
    CHECK(twids_conntable_count(&t) == 1);
    CHECK(twids_conntable_set_verdict(&t, id, TWIDS_VERDICT_DENY, "test") == 0);
    n = twids_conntable_snapshot(&t, out, 8);
    CHECK(n == 1 && out[0].id == id && out[0].verdict == TWIDS_VERDICT_DENY);
    CHECK(strcmp(out[0].reason, "test") == 0);
    CHECK(twids_conntable_find(&t, id, &c) == 0);
    CHECK(c.pid == 77 && c.rport == 55555);

    twids_buf_init(&b);
    twids_conn_format(&out[0], &b, 1);
    CHECK(strstr(b.data, "10.0.0.1:22") != NULL);
    CHECK(strstr(b.data, "10.0.0.2:55555") != NULL);
    CHECK(strstr(b.data, "deny") != NULL);
    twids_buf_free(&b);
    twids_conntable_free(&t);
}

static void test_got(void)
{
    char err[256];

    err[0] = '\0';
    CHECK(twids_hook_self_test(err, sizeof(err)) == 0);
    CHECK(twids_hook_supported() == 1);
    CHECK(twids_hook_engine_name() != NULL &&
          twids_hook_engine_name()[0] != '\0');
}

int main(void)
{
    test_util();
    test_buf();
    test_protocol();
    test_config();
    test_policy();
    test_eventlog();
    test_conns();
    test_got();

    printf("run_tests: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
