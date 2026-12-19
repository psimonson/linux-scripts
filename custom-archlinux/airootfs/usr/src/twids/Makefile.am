## TWIDS - Trip Wire Intrusion Detect System
## Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.

ACLOCAL_AMFLAGS = -I m4
AUTOMAKE_OPTIONS = foreign subdir-objects

SUBDIRS = include src/libtwids src/twidsd src/twidsctl src/twidshook tests

EXTRA_DIST = \
	README.md \
	config/twids.conf.example \
	docs/architecture.md \
	docs/protocol.md \
	docs/linux.md \
	docs/windows.md \
	docs/android.md \
	docs/security.md \
	scripts/build-windows.sh \
	scripts/build-android.sh \
	tests/twids_integration.sh \
	android/README.md \
	android/settings.gradle \
	android/build.gradle \
	android/gradle.properties \
	android/app/build.gradle \
	android/app/src/main/AndroidManifest.xml \
	android/app/src/main/jni/Android.mk \
	android/app/src/main/jni/Application.mk \
	android/app/src/main/jni/twids_jni.c \
	android/app/src/main/res/layout/activity_main.xml \
	android/app/src/main/res/values/strings.xml \
	android/app/src/main/java/com/example/twids/MainActivity.java \
	android/app/src/main/java/com/example/twids/TwidsNative.java \
	android/app/src/main/java/com/example/twids/TwidsService.java \
	android/app/src/main/java/com/example/twids/TwidsSetup.java

DISTCLEANFILES = config.h

.PHONY: android windows
android:
	scripts/build-android.sh
windows:
	scripts/build-windows.sh x86_64-w64-mingw32
