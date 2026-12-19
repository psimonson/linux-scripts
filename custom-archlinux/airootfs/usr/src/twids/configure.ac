dnl ---------------------------------------------------------------------------
dnl TWIDS - Trip Wire Intrusion Detect System
dnl Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
dnl ---------------------------------------------------------------------------
AC_PREREQ([2.69])
AC_INIT([twids], [0.1.0], [twids@example.invalid], [twids],
        [https://example.invalid/twids])
AC_CONFIG_SRCDIR([src/twidsd/main.c])
AC_CONFIG_HEADERS([config.h])
AC_CONFIG_MACRO_DIRS([m4])
AM_INIT_AUTOMAKE([foreign subdir-objects tar-pax no-dist-gzip dist-xz])
AM_SILENT_RULES([yes])

AC_PROG_CC
AC_PROG_INSTALL
AC_PROG_LN_S
AC_PROG_MAKE_SET
AC_USE_SYSTEM_EXTENSIONS

LT_INIT([shared static disable-static])

dnl ---------------------------------------------------------------------------
dnl Language level: the project is written in C89.  We ask the compiler to
dnl enforce that where possible, but we never let a compiler that cannot spell
dnl -std=c89 break the build.
dnl ---------------------------------------------------------------------------
TWIDS_CFLAGS=""
AC_MSG_CHECKING([whether $CC accepts -std=c89 -pedantic])
save_CFLAGS="$CFLAGS"
CFLAGS="$CFLAGS -std=c89 -pedantic"
AC_COMPILE_IFELSE([AC_LANG_PROGRAM([[]], [[]])],
                  [twids_c89=yes], [twids_c89=no])
CFLAGS="$save_CFLAGS"
AC_MSG_RESULT([$twids_c89])
AS_IF([test "x$twids_c89" = xyes], [
    TWIDS_CFLAGS="$TWIDS_CFLAGS -std=c89 -pedantic"
])

AC_ARG_ENABLE([werror],
    [AS_HELP_STRING([--enable-werror], [treat compiler warnings as errors])],
    [twids_werror=$enableval], [twids_werror=no])
AS_IF([test "x$twids_werror" = xyes], [
    TWIDS_CFLAGS="$TWIDS_CFLAGS -Wall -Wextra -Werror"
], [
    TWIDS_CFLAGS="$TWIDS_CFLAGS -Wall -Wextra"
])

AC_ARG_ENABLE([debug],
    [AS_HELP_STRING([--enable-debug], [build with -g -O0])],
    [twids_debug=$enableval], [twids_debug=no])
AS_IF([test "x$twids_debug" = xyes],
      [TWIDS_CFLAGS="$TWIDS_CFLAGS -g -O0"],
      [TWIDS_CFLAGS="$TWIDS_CFLAGS -O2"])
AC_SUBST([TWIDS_CFLAGS])

dnl ---------------------------------------------------------------------------
dnl Platform detection
dnl ---------------------------------------------------------------------------
AC_MSG_CHECKING([target platform])
case "$host_os" in
    *mingw*|*msys*|*windows*)
        twids_os=windows ;;
    *android*)
        twids_os=android ;;
    linux*)
        twids_os=linux ;;
    *)
        twids_os=unix ;;
esac
case "$host" in
    *android*) twids_os=android ;;
esac
AC_MSG_RESULT([$twids_os])
AC_SUBST([TWIDS_OS], [$twids_os])

AM_CONDITIONAL([TWIDS_WINDOWS], [test "x$twids_os" = xwindows])
AM_CONDITIONAL([TWIDS_ANDROID], [test "x$twids_os" = xandroid])
AM_CONDITIONAL([TWIDS_LINUX],   [test "x$twids_os" = xlinux])
AM_CONDITIONAL([TWIDS_POSIX],   [test "x$twids_os" != xwindows])

AC_DEFINE_UNQUOTED([TWIDS_PLATFORM_NAME], ["$twids_os"],
                   [Human readable target platform])

dnl ---------------------------------------------------------------------------
dnl Libraries and headers
dnl ---------------------------------------------------------------------------
AC_SEARCH_LIBS([dlopen], [dl], [], [])
DL_LIBS="$ac_cv_search_dlopen"
AS_IF([test "x$DL_LIBS" = "xnone required" || test "x$DL_LIBS" = "xno"], [DL_LIBS=""])
AC_SUBST([DL_LIBS])

AC_SEARCH_LIBS([pthread_create], [pthread], [], [])
PTHREAD_LIBS="$ac_cv_search_pthread_create"
AS_IF([test "x$PTHREAD_LIBS" = "xnone required" || test "x$PTHREAD_LIBS" = "xno"], [PTHREAD_LIBS=""])
AC_SUBST([PTHREAD_LIBS])

AC_CHECK_HEADERS([sys/socket.h sys/un.h netinet/in.h netinet/tcp.h arpa/inet.h \
                  poll.h pthread.h dlfcn.h link.h elf.h spawn.h \
                  linux/sock_diag.h linux/inet_diag.h linux/netlink.h \
                  sys/prctl.h sys/stat.h sys/time.h unistd.h signal.h \
                  windows.h winsock2.h ws2tcpip.h iphlpapi.h psapi.h])
AC_CHECK_FUNCS([clock_gettime clock_getres inet_pton inet_ntop accept4 \
                pipe2 getpeereid setresuid setresgid prctl])

AS_IF([test "x$twids_os" = xwindows], [
    WIN_LIBS="-lws2_32 -liphlpapi -lpsapi -ladvapi32 -lshell32 -luser32"
    AC_SUBST([WIN_LIBS])
], [
    WIN_LIBS=""
    AC_SUBST([WIN_LIBS])
])

dnl ---------------------------------------------------------------------------
dnl Default paths
dnl ---------------------------------------------------------------------------
AC_ARG_WITH([socket-path],
    [AS_HELP_STRING([--with-socket-path=PATH],
                    [default daemon IPC endpoint])],
    [twids_socket="$withval"], [twids_socket=""])
AS_IF([test "x$twids_socket" = x], [
    case "$twids_os" in
        windows) twids_socket='\\.\pipe\twidsd' ;;
        android) twids_socket='/data/local/tmp/twidsd.sock' ;;
        *)       twids_socket='/run/twids/twidsd.sock' ;;
    esac
])
AC_MSG_NOTICE([default IPC endpoint: $twids_socket])
AS_IF([test "x$twids_os" = xwindows], [
    AC_DEFINE_UNQUOTED([TWIDS_DEFAULT_SOCKET], ["\\\\.\\pipe\\twidsd"],
                       [Default IPC endpoint])
], [
    AC_DEFINE_UNQUOTED([TWIDS_DEFAULT_SOCKET], ["$twids_socket"],
                       [Default IPC endpoint])
])

dnl Resolve install-time directory variables now, because the daemon embeds
dnl the hook library path and the default configuration path as C strings.
if test "x$prefix" = xNONE; then
    twids_prefix="$ac_default_prefix"
else
    twids_prefix="$prefix"
fi
if test "x$exec_prefix" = xNONE; then
    twids_exec_prefix="$twids_prefix"
else
    twids_exec_prefix="$exec_prefix"
fi
AC_SUBST([twids_prefix])
AC_SUBST([twids_exec_prefix])

AC_ARG_WITH([config-path],
    [AS_HELP_STRING([--with-config-path=PATH],
                    [default daemon configuration file])],
    [twids_config="$withval"], [twids_config=""])
AS_IF([test "x$twids_config" = x], [
    twids_config="$twids_prefix/etc/twids.conf"
])
AC_DEFINE_UNQUOTED([TWIDS_DEFAULT_CONFIG], ["$twids_config"],
                   [Default configuration file])

dnl ---------------------------------------------------------------------------
dnl Hook library location (expanded at configure time so the daemon can find
dnl its preload object without guessing at run time).
dnl ---------------------------------------------------------------------------
twids_libdir="$libdir"
case "$twids_libdir" in
    '${exec_prefix}'*) twids_libdir="$twids_exec_prefix${twids_libdir#'${exec_prefix}'}" ;;
esac
case "$twids_libdir" in
    '${prefix}'*) twids_libdir="$twids_prefix${twids_libdir#'${prefix}'}" ;;
esac
twids_pkglibdir="$twids_libdir/twids"
case "$twids_os" in
    windows) twids_hook="$twids_pkglibdir/libtwidshook.dll" ;;
    *)       twids_hook="$twids_pkglibdir/libtwidshook.so" ;;
esac
AC_MSG_NOTICE([hook library: $twids_hook])
AC_DEFINE_UNQUOTED([TWIDS_HOOK_LIB], ["$twids_hook"], [Hook library path])
AC_DEFINE_UNQUOTED([TWIDS_PKGLIBDIR], ["$twids_pkglibdir"], [Private libdir])
AC_SUBST([twids_hook])

AC_ARG_ENABLE([hook],
    [AS_HELP_STRING([--disable-hook], [do not build the GOT/IAT hook library])],
    [twids_hook_enabled=$enableval], [twids_hook_enabled=yes])
AM_CONDITIONAL([TWIDS_HOOK], [test "x$twids_hook_enabled" = xyes])

dnl ---------------------------------------------------------------------------
dnl Output
dnl ---------------------------------------------------------------------------
AC_CONFIG_FILES([
    Makefile
    include/Makefile
    src/libtwids/Makefile
    src/twidsd/Makefile
    src/twidsctl/Makefile
    src/twidshook/Makefile
    tests/Makefile
])
AC_OUTPUT

AC_MSG_NOTICE([
TWIDS configuration:
  platform:      $twids_os
  CFLAGS:        $TWIDS_CFLAGS
  IPC endpoint:  $twids_socket
  config file:   $twids_config
  hook library:  $twids_hook
])
