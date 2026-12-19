/*
 * TWIDS - Android JNI bridge.
 *
 * Starts/stops twidsd inside the application process and exposes simple
 * request wrappers around the local IPC socket for the Java UI.
 *
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#include <jni.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include "twids.h"

struct twids_start_args {
    char *config_path;
    char *socket_path;
    char *log_path;
};

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t g_stop_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_t g_thread;
static int g_thread_valid = 0;
static int g_running = 0;
static int g_last_rc = 0;
static void *g_hook_handle = NULL;

static char *jstring_dup(JNIEnv *env, jstring js)
{
    const char *utf;
    char *out;

    if (js == NULL) {
        return NULL;
    }
    utf = (*env)->GetStringUTFChars(env, js, NULL);
    if (utf == NULL) {
        return NULL;
    }
    out = twids_strdup(utf);
    (*env)->ReleaseStringUTFChars(env, js, utf);
    return out;
}

static jstring new_string(JNIEnv *env, const char *s)
{
    if (s == NULL) {
        s = "";
    }
    return (*env)->NewStringUTF(env, s);
}

static void *twids_daemon_thread(void *arg)
{
    struct twids_start_args *a = (struct twids_start_args *)arg;
    int rc;

    rc = twidsd_run_embedded(a->config_path, a->socket_path, a->log_path);
    free(a->config_path);
    free(a->socket_path);
    free(a->log_path);
    free(a);

    pthread_mutex_lock(&g_lock);
    g_running = 0;
    g_last_rc = rc;
    pthread_mutex_unlock(&g_lock);
    return NULL;
}

JNIEXPORT jint JNICALL
Java_com_example_twids_TwidsNative_startDaemon(JNIEnv *env, jclass cls,
                                               jstring jconfig,
                                               jstring jsocket,
                                               jstring jlog)
{
    struct twids_start_args *a;
    pthread_t old;
    int join_old = 0;
    int rc;

    (void)cls;
    pthread_mutex_lock(&g_lock);
    if (g_running) {
        pthread_mutex_unlock(&g_lock);
        return 0;
    }
    if (g_thread_valid) {
        old = g_thread;
        g_thread_valid = 0;
        join_old = 1;
    }
    pthread_mutex_unlock(&g_lock);
    if (join_old) {
        pthread_join(old, NULL);
    }

    a = (struct twids_start_args *)calloc(1, sizeof(*a));
    if (a == NULL) {
        return -1;
    }
    a->config_path = jstring_dup(env, jconfig);
    a->socket_path = jstring_dup(env, jsocket);
    a->log_path = jstring_dup(env, jlog);

    pthread_mutex_lock(&g_lock);
    if (g_running) {
        pthread_mutex_unlock(&g_lock);
        free(a->config_path);
        free(a->socket_path);
        free(a->log_path);
        free(a);
        return 0;
    }
    g_running = 1;
    g_last_rc = 0;
    rc = pthread_create(&g_thread, NULL, twids_daemon_thread, a);
    if (rc == 0) {
        g_thread_valid = 1;
    } else {
        g_running = 0;
    }
    pthread_mutex_unlock(&g_lock);
    if (rc != 0) {
        free(a->config_path);
        free(a->socket_path);
        free(a->log_path);
        free(a);
        return -1;
    }
    return 0;
}

JNIEXPORT jint JNICALL
Java_com_example_twids_TwidsNative_stopDaemon(JNIEnv *env, jclass cls)
{
    pthread_t th;
    int has = 0;
    int i;

    (void)env;
    (void)cls;
    /* Serialize concurrent stop requests (activity + service onDestroy). */
    pthread_mutex_lock(&g_stop_lock);
    pthread_mutex_lock(&g_lock);
    if (g_thread_valid) {
        th = g_thread;
        has = 1;
    }
    pthread_mutex_unlock(&g_lock);
    if (!has) {
        pthread_mutex_unlock(&g_stop_lock);
        return 0;
    }

    /* Let twidsd_serve get past twidsd_reset_stop() before signalling it,
     * otherwise an immediate start-then-stop could lose the request. */
    for (i = 0; i < 400; i++) {
        int running;
        int alive;
        pthread_mutex_lock(&g_lock);
        alive = g_running;
        pthread_mutex_unlock(&g_lock);
        running = twidsd_is_running();
        if (running || !alive) {
            break;
        }
        twids_sleep_ms(5);
    }
    twidsd_request_stop();
    pthread_join(th, NULL);

    pthread_mutex_lock(&g_lock);
    g_thread_valid = 0;
    g_running = 0;
    pthread_mutex_unlock(&g_lock);
    pthread_mutex_unlock(&g_stop_lock);
    return 0;
}

JNIEXPORT jboolean JNICALL
Java_com_example_twids_TwidsNative_isRunning(JNIEnv *env, jclass cls)
{
    int running;

    (void)env;
    (void)cls;
    pthread_mutex_lock(&g_lock);
    running = g_running;
    pthread_mutex_unlock(&g_lock);
    return running ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jstring JNICALL
Java_com_example_twids_TwidsNative_version(JNIEnv *env, jclass cls)
{
    (void)cls;
    return new_string(env, twids_version());
}

JNIEXPORT jstring JNICALL
Java_com_example_twids_TwidsNative_engineName(JNIEnv *env, jclass cls)
{
    char buf[128];

    (void)cls;
    twids_snprintf(buf, sizeof(buf), "%s (%s)", twids_hook_engine_name(),
                   twids_platform_name());
    return new_string(env, buf);
}

JNIEXPORT jstring JNICALL
Java_com_example_twids_TwidsNative_selfTest(JNIEnv *env, jclass cls)
{
    char err[256];
    char out[512];

    (void)cls;
    err[0] = '\0';
    if (twids_hook_self_test(err, sizeof(err)) == 0) {
        twids_snprintf(out, sizeof(out), "GOT self-test OK (%s)",
                       twids_hook_engine_name());
    } else {
        twids_snprintf(out, sizeof(out), "GOT self-test FAILED: %s", err);
    }
    return new_string(env, out);
}

JNIEXPORT jstring JNICALL
Java_com_example_twids_TwidsNative_request(JNIEnv *env, jclass cls,
                                           jstring jsocket,
                                           jobjectArray jargv)
{
    char *sock = NULL;
    char **argv = NULL;
    jsize n;
    jsize i;
    struct twids_frame resp;
    char err[256];
    char *result;
    jstring out;
    int rc;

    (void)cls;
    sock = jstring_dup(env, jsocket);
    n = (*env)->GetArrayLength(env, jargv);
    if (n < 0) {
        n = 0;
    }
    if (n > TWIDS_MAX_TOKENS - 1) {
        n = TWIDS_MAX_TOKENS - 1;
    }
    argv = (char **)calloc((size_t)(n > 0 ? n : 1), sizeof(char *));
    if (argv == NULL) {
        free(sock);
        return new_string(env, "ERROR: out of memory");
    }
    for (i = 0; i < n; i++) {
        jstring js = (jstring)(*env)->GetObjectArrayElement(env, jargv, i);
        argv[i] = jstring_dup(env, js);
        if (js != NULL) {
            (*env)->DeleteLocalRef(env, js);
        }
        if (argv[i] == NULL) {
            argv[i] = twids_strdup("");
        }
    }
    err[0] = '\0';
    rc = twids_client_simple(sock, (int)n, argv, &resp, 4000, err,
                             sizeof(err));
    if (rc != 0) {
        size_t need = strlen(err) + 16;
        result = (char *)malloc(need);
        if (result != NULL) {
            twids_snprintf(result, need, "ERROR: %s", err);
        }
        out = new_string(env, result != NULL ? result : "ERROR");
    } else {
        result = twids_strdup(resp.payload != NULL ? resp.payload : "");
        out = new_string(env, result != NULL ? result : "");
        free(result);
        twids_frame_free(&resp);
    }
    for (i = 0; i < n; i++) {
        free(argv[i]);
    }
    free(argv);
    free(sock);
    return out;
}

JNIEXPORT jint JNICALL
Java_com_example_twids_TwidsNative_installSelfHooks(JNIEnv *env, jclass cls,
                                                    jstring jhook_path,
                                                    jstring jsocket)
{
    char *hook_path = NULL;
    char *sock = NULL;
    void *h;

    (void)cls;
    hook_path = jstring_dup(env, jhook_path);
    sock = jstring_dup(env, jsocket);
    if (sock != NULL && sock[0] != '\0') {
        setenv("TWIDS_SOCKET", sock, 1);
    }
    if (hook_path == NULL || hook_path[0] == '\0') {
        free(hook_path);
        free(sock);
        return -1;
    }
    h = dlopen(hook_path, RTLD_NOW | RTLD_LOCAL);
    if (h == NULL) {
        free(hook_path);
        free(sock);
        return -1;
    }
    if (g_hook_handle == NULL) {
        g_hook_handle = h;
    }
    free(hook_path);
    free(sock);
    return 0;
}
