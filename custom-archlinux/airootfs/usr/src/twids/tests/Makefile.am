## TWIDS - unit and integration tests.

AM_CPPFLAGS = -I$(top_srcdir)/include -I$(top_builddir)/include -I$(top_builddir)
AM_CFLAGS = $(TWIDS_CFLAGS)

check_PROGRAMS = run_tests
run_tests_SOURCES = run_tests.c
run_tests_LDADD = ../src/libtwids/libtwids.la $(PTHREAD_LIBS) $(DL_LIBS)

TESTS = run_tests
if TWIDS_POSIX
TESTS += twids_integration.sh
endif

EXTRA_DIST = twids_integration.sh
TEST_EXTENSIONS = .sh
SH_LOG_COMPILER = $(SHELL)
AM_TESTS_ENVIRONMENT = \
	TWIDSD=$(abs_top_builddir)/src/twidsd/twidsd; export TWIDSD; \
	TWIDSCTL=$(abs_top_builddir)/src/twidsctl/twidsctl; export TWIDSCTL; \
	TWIDS_BUILD=$(abs_top_builddir); export TWIDS_BUILD;
