package com.example.twids;

/**
 * JNI bridge to the native TWIDS library (libtwidsjni.so).
 */
public final class TwidsNative {
    static {
        System.loadLibrary("twidsjni");
    }

    private TwidsNative() {
    }

    public static native int startDaemon(String configPath, String socketPath,
                                         String logPath);

    public static native int stopDaemon();

    public static native boolean isRunning();

    public static native String version();

    public static native String engineName();

    public static native String selfTest();

    public static native String request(String socketPath, String[] tokens);

    public static native int installSelfHooks(String hookLibPath,
                                              String socketPath);
}
