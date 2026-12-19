## TWIDS - control client.

AM_CPPFLAGS = -I$(top_srcdir)/include -I$(top_builddir)/include -I$(top_builddir)
AM_CFLAGS = $(TWIDS_CFLAGS)

bin_PROGRAMS = twidsctl

twidsctl_SOURCES = \
	main.c \
	output.c \
	output.h

twidsctl_LDADD = ../libtwids/libtwids.la $(PTHREAD_LIBS) $(DL_LIBS) $(WIN_LIBS)
