## TWIDS - hooked library loaded into monitored processes.

AM_CPPFLAGS = -I$(top_srcdir)/include -I$(top_builddir)/include -I$(top_builddir)
AM_CFLAGS = $(TWIDS_CFLAGS)

if TWIDS_HOOK
pkglib_LTLIBRARIES = libtwidshook.la

if TWIDS_WINDOWS
libtwidshook_la_SOURCES = hook_win32.c
else
libtwidshook_la_SOURCES = hook_posix.c
endif

libtwidshook_la_LIBADD = ../libtwids/libtwids.la $(PTHREAD_LIBS) $(DL_LIBS) $(WIN_LIBS)
libtwidshook_la_LDFLAGS = -module -avoid-version -shared -rpath $(pkglibdir) -no-undefined
endif
