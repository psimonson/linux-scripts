# TWIDS - Android NDK build file.
#
# The Gradle app build compiles shared libraries only:
#   libtwids.so     core library
#   libtwidshook.so LD_PRELOAD / dlopen interposer for this process
#   libtwidsjni.so  JNI bridge embedding twidsd in the Android app process
#
# Setting TWIDS_ANDROID_DAEMON=1 also builds the twidsd and twidsctl
# executables (see scripts/build-android.sh for a standalone build).

LOCAL_PATH := $(call my-dir)
TWIDS_ROOT_REL := ../../../../..
TWIDS_ROOT := $(LOCAL_PATH)/$(TWIDS_ROOT_REL)

# ---------------------------------------------------------------------------
# libtwids
# ---------------------------------------------------------------------------
include $(CLEAR_VARS)
LOCAL_MODULE := twids
LOCAL_SRC_FILES := \
	$(TWIDS_ROOT_REL)/src/libtwids/buf.c \
	$(TWIDS_ROOT_REL)/src/libtwids/client.c \
	$(TWIDS_ROOT_REL)/src/libtwids/config.c \
	$(TWIDS_ROOT_REL)/src/libtwids/conns.c \
	$(TWIDS_ROOT_REL)/src/libtwids/conns_linux.c \
	$(TWIDS_ROOT_REL)/src/libtwids/eventlog.c \
	$(TWIDS_ROOT_REL)/src/libtwids/got_elf.c \
	$(TWIDS_ROOT_REL)/src/libtwids/ipc_unix.c \
	$(TWIDS_ROOT_REL)/src/libtwids/log.c \
	$(TWIDS_ROOT_REL)/src/libtwids/platform_posix.c \
	$(TWIDS_ROOT_REL)/src/libtwids/policy.c \
	$(TWIDS_ROOT_REL)/src/libtwids/protocol.c \
	$(TWIDS_ROOT_REL)/src/libtwids/util.c
LOCAL_C_INCLUDES := $(TWIDS_ROOT)/include
LOCAL_CFLAGS := -std=c89 -Wall -Wextra -D_GNU_SOURCE
LOCAL_LDLIBS := -ldl
include $(BUILD_SHARED_LIBRARY)

# ---------------------------------------------------------------------------
# libtwidshook
# ---------------------------------------------------------------------------
include $(CLEAR_VARS)
LOCAL_MODULE := twidshook
LOCAL_SRC_FILES := $(TWIDS_ROOT_REL)/src/twidshook/hook_posix.c
LOCAL_C_INCLUDES := $(TWIDS_ROOT)/include
LOCAL_CFLAGS := -std=c89 -Wall -Wextra -D_GNU_SOURCE
LOCAL_SHARED_LIBRARIES := twids
LOCAL_LDLIBS := -ldl
include $(BUILD_SHARED_LIBRARY)

# ---------------------------------------------------------------------------
# libtwidsjni (embedded daemon + JNI bridge)
# ---------------------------------------------------------------------------
include $(CLEAR_VARS)
LOCAL_MODULE := twidsjni
LOCAL_SRC_FILES := \
	twids_jni.c \
	$(TWIDS_ROOT_REL)/src/twidsd/main.c \
	$(TWIDS_ROOT_REL)/src/twidsd/daemon.c \
	$(TWIDS_ROOT_REL)/src/twidsd/handlers.c \
	$(TWIDS_ROOT_REL)/src/twidsd/connwatch.c \
	$(TWIDS_ROOT_REL)/src/twidsd/launch_posix.c \
	$(TWIDS_ROOT_REL)/src/twidsd/daemonize.c
LOCAL_C_INCLUDES := $(TWIDS_ROOT)/include
LOCAL_CFLAGS := -std=c89 -Wall -Wextra -D_GNU_SOURCE -DTWIDS_NO_DAEMON_MAIN
LOCAL_SHARED_LIBRARIES := twids
LOCAL_LDLIBS := -ldl
include $(BUILD_SHARED_LIBRARY)

# ---------------------------------------------------------------------------
# Optional command line tools for rooted / shell deployments.
# ---------------------------------------------------------------------------
ifneq ($(TWIDS_ANDROID_DAEMON),)

include $(CLEAR_VARS)
LOCAL_MODULE := twidsd
LOCAL_SRC_FILES := \
	$(TWIDS_ROOT_REL)/src/twidsd/main.c \
	$(TWIDS_ROOT_REL)/src/twidsd/daemon.c \
	$(TWIDS_ROOT_REL)/src/twidsd/handlers.c \
	$(TWIDS_ROOT_REL)/src/twidsd/connwatch.c \
	$(TWIDS_ROOT_REL)/src/twidsd/launch_posix.c \
	$(TWIDS_ROOT_REL)/src/twidsd/daemonize.c
LOCAL_C_INCLUDES := $(TWIDS_ROOT)/include
LOCAL_CFLAGS := -std=c89 -Wall -Wextra -D_GNU_SOURCE -fPIE
LOCAL_LDLIBS := -ldl
LOCAL_LDFLAGS := -fPIE -pie
LOCAL_SHARED_LIBRARIES := twids
include $(BUILD_EXECUTABLE)

include $(CLEAR_VARS)
LOCAL_MODULE := twidsctl
LOCAL_SRC_FILES := \
	$(TWIDS_ROOT_REL)/src/twidsctl/main.c \
	$(TWIDS_ROOT_REL)/src/twidsctl/output.c
LOCAL_C_INCLUDES := $(TWIDS_ROOT)/include
LOCAL_CFLAGS := -std=c89 -Wall -Wextra -D_GNU_SOURCE -fPIE
LOCAL_LDLIBS := -ldl
LOCAL_LDFLAGS := -fPIE -pie
LOCAL_SHARED_LIBRARIES := twids
include $(BUILD_EXECUTABLE)

endif
