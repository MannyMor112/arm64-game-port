package com.draco74.projectdigimon;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.os.Build;
import android.os.IBinder;
import android.os.PowerManager;

import java.io.File;

/**
 * Foreground service that downloads the OBB in the background even when the user
 * switches apps or locks the screen, showing a live progress notification.
 */
public class ObbDownloadService extends Service {
    private static final String CHANNEL_ID = "digimon_obb_download";
    private static final int NOTIF_ID = 11701;

    private static volatile boolean running = false;
    private static volatile String lastStatus = "Preparing download...";
    private static volatile int lastPercent = 0;
    private static volatile String lastError = null;
    private static volatile boolean completed = false;
    private static volatile ObbDownloader.Listener uiListener = null;

    private PowerManager.WakeLock wakeLock;

    public static void setListener(ObbDownloader.Listener listener) {
        uiListener = listener;
        if (listener != null) {
            if (completed) {
                listener.onProgress("Download complete!", 100);
            } else if (lastError != null && !running) {
                listener.onError(lastError);
            } else if (running) {
                listener.onProgress(lastStatus, lastPercent);
            }
        }
    }

    public static boolean isRunning() {
        return running;
    }

    public static void start(Context ctx) {
        Intent i = new Intent(ctx, ObbDownloadService.class);
        if (Build.VERSION.SDK_INT >= 26) {
            ctx.startForegroundService(i);
        } else {
            ctx.startService(i);
        }
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        ensureChannel();
        Notification n = buildNotification("Downloading Project Digimon data...", 0, true);
        if (Build.VERSION.SDK_INT >= 29) {
            startForeground(NOTIF_ID, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_DATA_SYNC);
        } else {
            startForeground(NOTIF_ID, n);
        }

        if (running) {
            return START_STICKY;
        }
        running = true;
        completed = false;
        lastError = null;
        lastPercent = 0;
        lastStatus = "Connecting to download server...";

        try {
            PowerManager pm = (PowerManager) getSystemService(POWER_SERVICE);
            if (pm != null) {
                wakeLock = pm.newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "ProjectDigimon:ObbDownload");
                wakeLock.acquire(60 * 60 * 1000L);
            }
        } catch (Throwable ignored) {}

        ObbDownloader.downloadAsync(getApplicationContext(), new ObbDownloader.Listener() {
            private long lastNotifMs = 0L;

            @Override
            public void onProgress(String status, int percent) {
                lastStatus = status;
                lastPercent = percent;
                ObbDownloader.Listener l = uiListener;
                if (l != null) l.onProgress(status, percent);
                long now = System.currentTimeMillis();
                if (now - lastNotifMs >= 1000 || percent == 100) {
                    lastNotifMs = now;
                    updateNotification(status.replace('\n', ' '), percent, true);
                }
            }

            @Override
            public void onComplete(File obbFile) {
                running = false;
                completed = true;
                lastError = null;
                lastPercent = 100;
                lastStatus = "Download complete!";
                releaseWakeLock();
                stopForeground(false);
                updateNotification("Download complete! Tap to play.", 100, false);
                ObbDownloader.Listener l = uiListener;
                if (l != null) l.onComplete(obbFile);
                stopSelf();
            }

            @Override
            public void onError(String message) {
                running = false;
                lastError = message;
                releaseWakeLock();
                stopForeground(false);
                updateNotification("Download paused: " + message, lastPercent, false);
                ObbDownloader.Listener l = uiListener;
                if (l != null) l.onError(message);
                stopSelf();
            }
        });

        return START_STICKY;
    }

    private void releaseWakeLock() {
        try {
            if (wakeLock != null && wakeLock.isHeld()) wakeLock.release();
        } catch (Throwable ignored) {}
    }

    @Override
    public void onDestroy() {
        releaseWakeLock();
        super.onDestroy();
    }

    private void ensureChannel() {
        if (Build.VERSION.SDK_INT >= 26) {
            NotificationManager nm = (NotificationManager) getSystemService(NOTIFICATION_SERVICE);
            if (nm != null && nm.getNotificationChannel(CHANNEL_ID) == null) {
                NotificationChannel ch = new NotificationChannel(
                        CHANNEL_ID, "Game Data Download", NotificationManager.IMPORTANCE_LOW);
                ch.setDescription("Background download progress for Project Digimon game data");
                nm.createNotificationChannel(ch);
            }
        }
    }

    private Notification buildNotification(String text, int percent, boolean ongoing) {
        Intent tap = new Intent(this, DigimonActivity.class);
        tap.setFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP | Intent.FLAG_ACTIVITY_CLEAR_TOP);
        int piFlags = Build.VERSION.SDK_INT >= 23
                ? (PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE)
                : PendingIntent.FLAG_UPDATE_CURRENT;
        PendingIntent pi = PendingIntent.getActivity(this, 0, tap, piFlags);

        Notification.Builder b = Build.VERSION.SDK_INT >= 26
                ? new Notification.Builder(this, CHANNEL_ID)
                : new Notification.Builder(this);
        b.setContentTitle("Project Digimon Rumble Arena")
         .setContentText(text)
         .setSmallIcon(android.R.drawable.stat_sys_download)
         .setContentIntent(pi)
         .setOngoing(ongoing)
         .setOnlyAlertOnce(true);
        if (ongoing) {
            b.setProgress(100, Math.max(0, Math.min(100, percent)), percent <= 0);
        } else {
            b.setSmallIcon(android.R.drawable.stat_sys_download_done)
             .setAutoCancel(true);
        }
        return b.build();
    }

    private void updateNotification(String text, int percent, boolean ongoing) {
        try {
            NotificationManager nm = (NotificationManager) getSystemService(NOTIFICATION_SERVICE);
            if (nm != null) {
                nm.notify(NOTIF_ID, buildNotification(text, percent, ongoing));
            }
        } catch (Throwable ignored) {}
    }
}
