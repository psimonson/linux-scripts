package com.example.twids;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.Service;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.os.Build;
import android.os.IBinder;

/** Optional foreground keep-alive that hosts the embedded twidsd daemon. */
public class TwidsService extends Service {
    private static final String CHANNEL_ID = "twids";
    private static final int NOTIFICATION_ID = 1;

    @Override
    public void onCreate() {
        super.onCreate();
        if (Build.VERSION.SDK_INT >= 26) {
            NotificationManager nm =
                    (NotificationManager) getSystemService(NOTIFICATION_SERVICE);
            if (nm != null) {
                NotificationChannel ch = new NotificationChannel(CHANNEL_ID,
                        "TWIDS daemon",
                        NotificationManager.IMPORTANCE_LOW);
                nm.createNotificationChannel(ch);
            }
        }
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        try {
            TwidsSetup.writeConfig(this);
            if (!TwidsNative.isRunning()) {
                TwidsNative.startDaemon(
                        TwidsSetup.configFile(this).getAbsolutePath(),
                        TwidsSetup.socketFile(this).getAbsolutePath(),
                        TwidsSetup.logFile(this).getAbsolutePath());
            }
        } catch (IOException ignored) {
            // The activity reports configuration errors.
        }
        Notification.Builder builder;
        if (Build.VERSION.SDK_INT >= 26) {
            builder = new Notification.Builder(this, CHANNEL_ID);
        } else {
            builder = new Notification.Builder(this);
        }
        Notification n = builder
                .setContentTitle("TWIDS active")
                .setContentText("Trip Wire Intrusion Detect System is running")
                .setSmallIcon(android.R.drawable.ic_lock_lock)
                .build();
        if (Build.VERSION.SDK_INT >= 29) {
            startForeground(NOTIFICATION_ID, n,
                    ServiceInfo.FOREGROUND_SERVICE_TYPE_DATA_SYNC);
        } else {
            startForeground(NOTIFICATION_ID, n);
        }
        return START_STICKY;
    }

    @Override
    public void onDestroy() {
        TwidsNative.stopDaemon();
        super.onDestroy();
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }
}
