## TWIDS - core library.

AM_CPPFLAGS = -I$(top_srcdir)/include -I$(top_builddir)/include -I$(top_builddir)
AM_CFLAGS = $(TWIDS_CFLAGS)

lib_LTLIBRARIES = libtwids.la

libtwids_la_SOURCES = \
	buf.c \
	client.c \
	config.c \
	conns.c \
	eventlog.c \
	log.c \
	policy.c \
	protocol.c \
	util.c

if TWIDS_WINDOWS
libtwids_la_SOURCES += \
	conns_win32.c \
	got_iat.c \
	ipc_win32.c \
	platform_win32.c
else
libtwids_la_SOURCES += \
	conns_linux.c \
	got_elf.c \
	ipc_unix.c \
	platform_posix.c
endif

libtwids_la_LIBADD = $(PTHREAD_LIBS) $(DL_LIBS) $(WIN_LIBS)
libtwids_la_LDFLAGS = -version-info 0:1:0 -no-undefined
