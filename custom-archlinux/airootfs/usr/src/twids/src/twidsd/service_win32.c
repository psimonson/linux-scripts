/*
 * TWIDS - minimal Windows Service Control Manager integration.
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#include "daemon_int.h"

#ifdef TWIDS_OS_WINDOWS

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TWIDS_SVC_NAME "twidsd"

static SERVICE_STATUS_HANDLE g_status_handle = NULL;
static SERVICE_STATUS g_status;
static HANDLE g_stop_event = NULL;
static HANDLE g_worker = NULL;
static struct twids_config g_svc_cfg;

static void svc_set_state(DWORD state, DWORD win32_exit, DWORD wait_hint)
{
    static DWORD check_point = 1;

    g_status.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    g_status.dwCurrentState = state;
    g_status.dwWin32ExitCode = win32_exit;
    g_status.dwWaitHint = wait_hint;
    g_status.dwControlsAccepted =
        (state == SERVICE_RUNNING) ? SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN : 0;
    g_status.dwCheckPoint =
        (state == SERVICE_RUNNING || state == SERVICE_STOPPED) ? 0 : check_point++;
    SetServiceStatus(g_status_handle, &g_status);
}

static void WINAPI svc_ctrl(DWORD ctrl)
{
    if (ctrl == SERVICE_CONTROL_STOP || ctrl == SERVICE_CONTROL_SHUTDOWN) {
        svc_set_state(SERVICE_STOP_PENDING, NO_ERROR, 3000);
        if (g_stop_event != NULL) {
            SetEvent(g_stop_event);
        }
        twidsd_request_stop();
        {
            twids_conn_t *c;
            char werr[64];
            c = twids_conn_connect(g_svc_cfg.socket_path, 100,
                                   werr, sizeof(werr));
            if (c != NULL) {
                twids_conn_close(c);
            }
        }
    }
}

static DWORD WINAPI svc_worker(LPVOID arg)
{
    struct twids_config *cfg = (struct twids_config *)arg;
    twidsd_serve(cfg, 1);
    return 0;
}

static void WINAPI svc_main(DWORD argc, LPSTR *argv)
{
    char err[256];
    char logpath[MAX_PATH];
    DWORD waited;

    (void)argc;
    (void)argv;
    g_status_handle = RegisterServiceCtrlHandlerA(TWIDS_SVC_NAME, svc_ctrl);
    if (g_status_handle == NULL) {
        return;
    }
    memset(&g_status, 0, sizeof(g_status));
    svc_set_state(SERVICE_START_PENDING, NO_ERROR, 3000);

    twids_config_defaults(&g_svc_cfg);
    err[0] = '\0';
    if (twids_config_load(&g_svc_cfg, TWIDS_DEFAULT_CONFIG, err,
                          sizeof(err)) != 0) {
        twids_log_init(NULL, TWIDS_LOG_INFO);
        twids_log(TWIDS_LOG_ERROR, "service config: %s", err);
        svc_set_state(SERVICE_STOPPED, ERROR_SERVICE_SPECIFIC_ERROR, 0);
        return;
    }
    if (g_svc_cfg.logfile[0] == '\0') {
        if (GetTempPathA(sizeof(logpath), logpath) > 0) {
            twids_strlcat(logpath, "twidsd.log", sizeof(logpath));
            twids_log_init(logpath, twids_log_level_from_name(g_svc_cfg.log_level));
        }
    } else {
        twids_log_init(g_svc_cfg.logfile,
                       twids_log_level_from_name(g_svc_cfg.log_level));
    }

    g_stop_event = CreateEventA(NULL, TRUE, FALSE, NULL);
    g_worker = CreateThread(NULL, 0, svc_worker, &g_svc_cfg, 0, NULL);
    if (g_worker == NULL) {
        svc_set_state(SERVICE_STOPPED, GetLastError(), 0);
        return;
    }
    svc_set_state(SERVICE_RUNNING, NO_ERROR, 0);
    waited = WaitForSingleObject(g_stop_event, INFINITE);
    (void)waited;
    twidsd_request_stop();
    WaitForSingleObject(g_worker, 5000);
    CloseHandle(g_worker);
    CloseHandle(g_stop_event);
    g_stop_event = NULL;
    twids_log(TWIDS_LOG_INFO, "service stopped");
    twids_log_shutdown();
    svc_set_state(SERVICE_STOPPED, NO_ERROR, 0);
}

int twids_win_service_dispatch(void)
{
    SERVICE_TABLE_ENTRYA table[2];
    table[0].lpServiceName = (LPSTR)TWIDS_SVC_NAME;
    table[0].lpServiceProc = svc_main;
    table[1].lpServiceName = NULL;
    table[1].lpServiceProc = NULL;
    if (!StartServiceCtrlDispatcherA(table)) {
        fprintf(stderr, "StartServiceCtrlDispatcher failed: %lu\n",
                (unsigned long)GetLastError());
        return 1;
    }
    return 0;
}

int twids_win_service_install(void)
{
    SC_HANDLE scm;
    SC_HANDLE svc;
    char path[MAX_PATH];
    char bin[MAX_PATH + 32];
    DWORD len;

    len = GetModuleFileNameA(NULL, path, sizeof(path));
    if (len == 0 || len >= sizeof(path)) {
        fprintf(stderr, "cannot determine executable path\n");
        return 1;
    }
    twids_snprintf(bin, sizeof(bin), "\"%s\" --service", path);
    scm = OpenSCManagerA(NULL, NULL, SC_MANAGER_ALL_ACCESS);
    if (scm == NULL) {
        fprintf(stderr, "OpenSCManager failed: %lu (run as administrator)\n",
                (unsigned long)GetLastError());
        return 1;
    }
    svc = CreateServiceA(scm, TWIDS_SVC_NAME, "TWIDS Intrusion Detection Daemon",
                         SERVICE_ALL_ACCESS, SERVICE_WIN32_OWN_PROCESS,
                         SERVICE_DEMAND_START, SERVICE_ERROR_NORMAL,
                         bin, NULL, NULL, NULL, NULL, NULL);
    if (svc == NULL) {
        DWORD e = GetLastError();
        if (e == ERROR_SERVICE_EXISTS) {
            printf("service '%s' already exists\n", TWIDS_SVC_NAME);
            CloseServiceHandle(scm);
            return 0;
        }
        fprintf(stderr, "CreateService failed: %lu\n", (unsigned long)e);
        CloseServiceHandle(scm);
        return 1;
    }
    CloseServiceHandle(svc);
    CloseServiceHandle(scm);
    printf("installed service '%s' (start with: sc start %s)\n",
           TWIDS_SVC_NAME, TWIDS_SVC_NAME);
    return 0;
}

int twids_win_service_remove(void)
{
    SC_HANDLE scm;
    SC_HANDLE svc;
    SERVICE_STATUS st;

    scm = OpenSCManagerA(NULL, NULL, SC_MANAGER_ALL_ACCESS);
    if (scm == NULL) {
        fprintf(stderr, "OpenSCManager failed: %lu\n",
                (unsigned long)GetLastError());
        return 1;
    }
    svc = OpenServiceA(scm, TWIDS_SVC_NAME, SERVICE_STOP | DELETE |
                       SERVICE_QUERY_STATUS);
    if (svc == NULL) {
        fprintf(stderr, "OpenService failed: %lu\n",
                (unsigned long)GetLastError());
        CloseServiceHandle(scm);
        return 1;
    }
    ControlService(svc, SERVICE_CONTROL_STOP, &st);
    if (!DeleteService(svc)) {
        fprintf(stderr, "DeleteService failed: %lu\n",
                (unsigned long)GetLastError());
        CloseServiceHandle(svc);
        CloseServiceHandle(scm);
        return 1;
    }
    CloseServiceHandle(svc);
    CloseServiceHandle(scm);
    printf("removed service '%s'\n", TWIDS_SVC_NAME);
    return 0;
}

#endif /* TWIDS_OS_WINDOWS */
