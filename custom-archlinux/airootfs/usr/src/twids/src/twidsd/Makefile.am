## TWIDS - daemon.

AM_CPPFLAGS = -I$(top_srcdir)/include -I$(top_builddir)/include -I$(top_builddir)
AM_CFLAGS = $(TWIDS_CFLAGS)

sbin_PROGRAMS = twidsd

twidsd_SOURCES = \
	connwatch.c \
	daemon.c \
	handlers.c \
	main.c

if TWIDS_WINDOWS
twidsd_SOURCES += \
	launch_win32.c \
	service_win32.c
else
twidsd_SOURCES += \
	daemonize.c \
	launch_posix.c
endif

twidsd_LDADD = ../libtwids/libtwids.la $(PTHREAD_LIBS) $(DL_LIBS) $(WIN_LIBS)
