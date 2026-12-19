/*
 * TWIDS - platform abstraction (POSIX / Windows, including Android).
 *
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#ifndef TWIDS_PLATFORM_H
#define TWIDS_PLATFORM_H

#ifdef HAVE_CONFIG_H
# include <config.h>
#endif

#include "twids/types.h"

#include <stdio.h>
#include <stdarg.h>

#if defined(_WIN32) || defined(__MINGW32__)
# ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
# endif
# ifndef _WIN32_WINNT
#  define _WIN32_WINNT 0x0600
# endif
# include <winsock2.h>
# include <ws2tcpip.h>
# include <windows.h>
# define TWIDS_OS_WINDOWS 1
typedef SOCKET twids_socket_t;
typedef HANDLE twids_thread_t;
typedef CRITICAL_SECTION twids_mutex_t;
# define TWIDS_INVALID_SOCKET INVALID_SOCKET
#else
# include <sys/types.h>
# include <sys/socket.h>
# include <pthread.h>
# define TWIDS_OS_POSIX 1
typedef int twids_socket_t;
typedef pthread_t twids_thread_t;
typedef pthread_mutex_t twids_mutex_t;
# define TWIDS_INVALID_SOCKET (-1)
#endif

#if defined(__ANDROID__)
# define TWIDS_OS_ANDROID 1
#endif

#ifndef TWIDS_DEFAULT_SOCKET
# if defined(__ANDROID__)
#  define TWIDS_DEFAULT_SOCKET "/data/local/tmp/twidsd.sock"
# elif defined(TWIDS_OS_WINDOWS)
#  define TWIDS_DEFAULT_SOCKET "\\\\.\\pipe\\twidsd"
# else
#  define TWIDS_DEFAULT_SOCKET "/run/twids/twidsd.sock"
# endif
#endif
#ifndef TWIDS_DEFAULT_CONFIG
# if defined(__ANDROID__)
#  define TWIDS_DEFAULT_CONFIG "/data/local/tmp/twids.conf"
# else
#  define TWIDS_DEFAULT_CONFIG "/etc/twids.conf"
# endif
#endif
#ifndef TWIDS_HOOK_LIB
# if defined(__ANDROID__)
#  define TWIDS_HOOK_LIB "libtwidshook.so"
# elif defined(TWIDS_OS_WINDOWS)
#  define TWIDS_HOOK_LIB "libtwidshook.dll"
# else
#  define TWIDS_HOOK_LIB "/usr/local/lib/twids/libtwidshook.so"
# endif
#endif
#ifndef TWIDS_PLATFORM_NAME
# if defined(__ANDROID__)
#  define TWIDS_PLATFORM_NAME "android"
# elif defined(TWIDS_OS_WINDOWS)
#  define TWIDS_PLATFORM_NAME "windows"
# elif defined(__linux__)
#  define TWIDS_PLATFORM_NAME "linux"
# else
#  define TWIDS_PLATFORM_NAME "unix"
# endif
#endif

#define TWIDS_PATH_MAX 512
#define TWIDS_COMM_MAX 32
#define TWIDS_ADDR_MAX 64

/* Networking ------------------------------------------------------------- */
int  twids_net_init(void);
void twids_net_cleanup(void);
int  twids_sock_close(twids_socket_t s);
int  twids_sock_errno(void);
void twids_sock_strerror(int err, char *buf, size_t buflen);
int  twids_sock_set_nonblock(twids_socket_t s, int on);
int  twids_sock_set_cloexec(twids_socket_t s);
int  twids_sock_send(twids_socket_t s, const void *buf, size_t len);
int  twids_sock_recv(twids_socket_t s, void *buf, size_t len);
long twids_sock_peer_uid(twids_socket_t s);
int  twids_sock_wait(twids_socket_t s, int for_write, int timeout_ms);

/* Process / identity ----------------------------------------------------- */
long twids_getpid(void);
long twids_getppid(void);
long twids_getuid(void);
int  twids_get_comm(long pid, char *out, size_t outlen);
int  twids_is_admin(void);

/* Time ------------------------------------------------------------------- */
unsigned long twids_now_ms(void);       /* monotonic milliseconds */
unsigned long twids_now_sec(void);      /* wall clock epoch seconds */
void          twids_sleep_ms(unsigned long ms);

/* Threads ---------------------------------------------------------------- */
int  twids_mutex_init(twids_mutex_t *m);
void twids_mutex_destroy(twids_mutex_t *m);
void twids_mutex_lock(twids_mutex_t *m);
void twids_mutex_unlock(twids_mutex_t *m);

int  twids_thread_create(twids_thread_t *t, void *(*fn)(void *), void *arg);
int  twids_thread_join(twids_thread_t t);
int  twids_thread_detach(twids_thread_t t);
void twids_thread_exit(void);

/* Formatting / randomness ------------------------------------------------ */
int  twids_vsnprintf(char *buf, size_t len, const char *fmt, va_list ap);
int  twids_snprintf(char *buf, size_t len, const char *fmt, ...);
twids_u32 twids_random_u32(void);

/* Hook deployment -------------------------------------------------------- */
int twids_platform_install_hooks(const char *hook_path, char *err, size_t errlen);
int twids_platform_uninstall_hooks(const char *hook_path, char *err, size_t errlen);
int twids_platform_inject(const char *hook_path, long pid, char *err, size_t errlen);
int twids_platform_hooks_installed(const char *hook_path);

/* Small string helpers (implemented in util.c) --------------------------- */
size_t twids_strlcpy(char *dst, const char *src, size_t size);
size_t twids_strlcat(char *dst, const char *src, size_t size);
char  *twids_strdup(const char *s);
void   twids_sanitize(char *s);
int    twids_parse_long(const char *s, long *out);
int    twids_parse_bool(const char *s);
int    twids_glob_match(const char *pattern, const char *text);
char  *twids_trim(char *s);

#endif /* TWIDS_PLATFORM_H */
