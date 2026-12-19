/*
 * TWIDS - twidsd daemon entry point.
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#include "daemon_int.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void usage(FILE *fp)
{
    fprintf(fp,
        "twidsd %s - Trip Wire Intrusion Detect System daemon\n"
        "\n"
        "Usage: twidsd [options]\n"
        "  -f, --foreground        stay in the foreground\n"
        "  -c, --config FILE       configuration file (default %s)\n"
        "  -s, --socket PATH       override IPC endpoint\n"
        "  -l, --logfile FILE      override log file ('-' for stderr)\n"
        "  -d, --debug             debug logging\n",
        twids_version(), TWIDS_DEFAULT_CONFIG);
    fprintf(fp,
        "      --check-config      validate configuration and exit\n"
        "      --self-test         run GOT/IAT hook engine self test and exit\n"
        "      --version           print version and exit\n"
        "  -h, --help              this help\n"
#ifdef TWIDS_OS_WINDOWS
        "      --install-service   register the Windows service\n"
        "      --remove-service    delete the Windows service\n"
        "      --service           run under the Service Control Manager\n"
#endif
        );
}

static int run_configured(struct twids_config *cfg, int foreground,
                          int write_pid)
{
    char err[256];
    int level;

    err[0] = '\0';
    cfg->foreground = foreground ? 1 : 0;
    if (!foreground && strcmp(cfg->logfile, "-") != 0 &&
        strcmp(cfg->logfile, "stderr") != 0) {
#ifndef TWIDS_OS_WINDOWS
        if (cfg->logfile[0] == '\0') {
            twids_snprintf(cfg->logfile, sizeof(cfg->logfile),
                           "/tmp/twidsd-%ld.log", twids_getuid());
        }
        if (twidsd_daemonize(cfg->pidfile, err, sizeof(err)) != 0) {
            fprintf(stderr, "twidsd: %s\n", err);
            return 1;
        }
#endif
    }
    level = twids_log_level_from_name(cfg->log_level);
    if (twids_log_init(cfg->logfile, level) != 0) {
        fprintf(stderr, "twidsd: cannot open log file '%s', using stderr\n",
                cfg->logfile);
    }
    twids_log(TWIDS_LOG_INFO, "twidsd %s starting on %s (pid %ld)",
              twids_version(), twids_platform_name(), twids_getpid());
    return twidsd_serve(cfg, write_pid);
}

static int file_exists(const char *path)
{
    FILE *fp = fopen(path, "rb");
    if (fp == NULL) {
        return 0;
    }
    fclose(fp);
    return 1;
}

int twidsd_main(int argc, char **argv)
{
    struct twids_config cfg;
    const char *config_path = TWIDS_DEFAULT_CONFIG;
    const char *socket_override = NULL;
    const char *log_override = NULL;
    int config_given = 0;
    int foreground = 0;
    int force_debug = 0;
    int check_only = 0;
    int self_test = 0;
    char err[256];
    int i;

    twids_config_defaults(&cfg);

    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "-f") == 0 || strcmp(a, "--foreground") == 0) {
            foreground = 1;
        } else if (strcmp(a, "-c") == 0 || strcmp(a, "--config") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "twidsd: %s needs an argument\n", a);
                return 2;
            }
            config_path = argv[++i];
            config_given = 1;
        } else if (strncmp(a, "--config=", 9) == 0) {
            config_path = a + 9;
            config_given = 1;
        } else if (strcmp(a, "-s") == 0 || strcmp(a, "--socket") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "twidsd: %s needs an argument\n", a);
                return 2;
            }
            socket_override = argv[++i];
        } else if (strncmp(a, "--socket=", 9) == 0) {
            socket_override = a + 9;
        } else if (strcmp(a, "-l") == 0 || strcmp(a, "--logfile") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "twidsd: %s needs an argument\n", a);
                return 2;
            }
            log_override = argv[++i];
        } else if (strncmp(a, "--logfile=", 10) == 0) {
            log_override = a + 10;
        } else if (strcmp(a, "-d") == 0 || strcmp(a, "--debug") == 0) {
            force_debug = 1;
        } else if (strcmp(a, "--check-config") == 0) {
            check_only = 1;
        } else if (strcmp(a, "--self-test") == 0) {
            self_test = 1;
        } else if (strcmp(a, "--version") == 0) {
            printf("twidsd %s (%s, %s)\n", twids_version(),
                   TWIDS_PLATFORM_NAME, twids_hook_engine_name());
            return 0;
        } else if (strcmp(a, "-h") == 0 || strcmp(a, "--help") == 0) {
            usage(stdout);
            return 0;
#ifdef TWIDS_OS_WINDOWS
        } else if (strcmp(a, "--install-service") == 0) {
            return twids_win_service_install();
        } else if (strcmp(a, "--remove-service") == 0) {
            return twids_win_service_remove();
        } else if (strcmp(a, "--service") == 0) {
            return twids_win_service_dispatch();
#endif
        } else {
            fprintf(stderr, "twidsd: unknown option '%s'\n", a);
            usage(stderr);
            return 2;
        }
    }

    if (config_given && !file_exists(config_path)) {
        fprintf(stderr, "twidsd: configuration file '%s' not found\n",
                config_path);
        return 2;
    }
    err[0] = '\0';
    if (twids_config_load(&cfg, config_path, err, sizeof(err)) != 0) {
        fprintf(stderr, "twidsd: %s\n", err);
        return 2;
    }
    if (socket_override != NULL) {
        twids_strlcpy(cfg.socket_path, socket_override,
                      sizeof(cfg.socket_path));
    }
    if (log_override != NULL) {
        twids_strlcpy(cfg.logfile, log_override, sizeof(cfg.logfile));
    }
    if (foreground) {
        cfg.foreground = 1;
    }
    if (force_debug) {
        twids_strlcpy(cfg.log_level, "debug", sizeof(cfg.log_level));
    }

    {
        struct twids_policy pol;
        if (twids_policy_build(&pol, &cfg, err, sizeof(err)) != 0) {
            fprintf(stderr, "twidsd: %s\n", err);
            return 2;
        }
    }

    if (check_only) {
        printf("configuration OK: %s\n", cfg.config_path);
        printf("platform=%s mode=%s enforce=%d auto_drop=%d\n",
               TWIDS_PLATFORM_NAME, cfg.mode, cfg.enforce, cfg.auto_drop);
        printf("socket=%s pidfile=%s logfile=%s\n", cfg.socket_path,
               cfg.pidfile, cfg.logfile[0] != '\0' ? cfg.logfile : "(stderr)");
        printf("allow_cidrs=%s\nprotect_ports=%s\ndrop_ports=%s\n",
               cfg.allow_cidrs, cfg.protect_ports, cfg.drop_ports);
        printf("allow_exec=%s\ndeny_exec=%s\n", cfg.allow_exec, cfg.deny_exec);
        return 0;
    }
    if (self_test) {
        err[0] = '\0';
        if (twids_hook_self_test(err, sizeof(err)) != 0) {
            fprintf(stderr, "self-test FAILED (%s): %s\n",
                    twids_hook_engine_name(), err);
            return 1;
        }
        printf("self-test OK (%s)\n", twids_hook_engine_name());
        return 0;
    }

    return run_configured(&cfg, foreground || cfg.foreground, 1);
}

int twidsd_run_embedded(const char *config_path, const char *socket_path,
                        const char *logfile)
{
    struct twids_config cfg;
    char err[256];

    twids_config_defaults(&cfg);
    if (config_path != NULL && config_path[0] != '\0') {
        err[0] = '\0';
        if (twids_config_load(&cfg, config_path, err, sizeof(err)) != 0) {
            fprintf(stderr, "twidsd: %s\n", err);
            return 1;
        }
    }
    if (socket_path != NULL && socket_path[0] != '\0') {
        twids_strlcpy(cfg.socket_path, socket_path, sizeof(cfg.socket_path));
    }
    if (logfile != NULL && logfile[0] != '\0') {
        twids_strlcpy(cfg.logfile, logfile, sizeof(cfg.logfile));
    }
    twids_log_init(cfg.logfile, twids_log_level_from_name(cfg.log_level));
    return twidsd_serve(&cfg, 0);
}

#ifndef TWIDS_NO_DAEMON_MAIN
int main(int argc, char **argv)
{
    return twidsd_main(argc, argv);
}
#endif
