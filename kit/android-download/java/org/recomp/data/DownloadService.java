package org.recomp.data;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.net.wifi.WifiManager;
import android.os.IBinder;
import android.os.PowerManager;
import java.io.File;

/* Runs the download as a foreground service: it goes on with the app closed or the screen off, and shows a notification with a
 * Pause button. The start screen reads the static state; DownloadUi does that for you. */
public class DownloadService extends Service {
    static volatile boolean running, stop, tokenRefused;
    static volatile String status = "", error;
    static volatile long done, total, rate;
    private static final String CHANNEL = "game-files", PAUSE = "pause";
    private static final int ID = 7001;
    private PowerManager.WakeLock cpu;
    private WifiManager.WifiLock wifi;

    static void start(Context c, File dir) {
        c.getSharedPreferences("recomp-download", 0).edit().putString("dir", dir.getAbsolutePath()).apply();
        c.startForegroundService(new Intent(c, DownloadService.class));
    }
    /* assets/gogdata.txt (the player's GOG account) or assets/gamedata.txt (a zip on a server) */
    static Source source(Context c) throws java.io.IOException {
        try (java.io.InputStream in = c.getAssets().open("gogdata.txt")) { return GogData.parse(in); }
        catch (java.io.FileNotFoundException e) { return GameData.parse(c.getAssets().open("gamedata.txt")); }
    }
    @Override public IBinder onBind(Intent i) { return null; }

    @Override
    public int onStartCommand(Intent intent, int flags, int id) {
        NotificationManager nm = getSystemService(NotificationManager.class);
        nm.createNotificationChannel(new NotificationChannel(CHANNEL, "Game files", NotificationManager.IMPORTANCE_LOW));
        startForeground(ID, note("Preparing", true), ServiceInfo.FOREGROUND_SERVICE_TYPE_DATA_SYNC);
        if (intent != null && PAUSE.equals(intent.getAction())) {
            stop = true;
            if (!running) { stopForeground(true); stopSelf(); }
            return START_NOT_STICKY;
        }
        if (running) return START_STICKY;
        String dir = getSharedPreferences("recomp-download", 0).getString("dir", null);
        if (dir == null) { stopForeground(true); stopSelf(); return START_NOT_STICKY; }
        running = true; stop = false; tokenRefused = false; error = null; status = "Connecting"; done = total = rate = 0;
        cpu = getSystemService(PowerManager.class).newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "recomp:download");
        cpu.acquire(6 * 3600 * 1000L);
        wifi = getApplicationContext().getSystemService(WifiManager.class).createWifiLock(WifiManager.WIFI_MODE_FULL_HIGH_PERF, "recomp:download");
        wifi.acquire();
        new Thread(() -> work(new File(dir), nm), "download").start();
        return START_STICKY;        /* started again with the same folder if the system needs the memory in between */
    }

    private void work(File dir, NotificationManager nm) {
        try {
            Source g = source(this);
            Source.Secret secret = new Source.Secret() {
                @Override public String get() { return TokenStore.get(DownloadService.this); }
                @Override public void put(String s) throws java.io.IOException {
                    try { TokenStore.put(DownloadService.this, s); } catch (Exception e) { throw new java.io.IOException("cannot store the sign-in: " + e); }
                }
            };
            g.download(dir, secret, new Source.Listener() {
                long last, lastDone, mark;
                @Override public boolean cancelled() { return stop; }
                @Override public void progress(String what, long d, long t) {
                    status = what; done = d; total = t;
                    long now = System.nanoTime();
                    if (mark == 0) { mark = now; lastDone = d; }
                    if (now - last < 1000000000L) return;
                    if (now - mark > 3000000000L) { rate = (long) ((d - lastDone) * 1e9 / (now - mark)); mark = now; lastDone = d; }
                    last = now;
                    nm.notify(ID, note(line(), true));
                }
            });
        } catch (Source.AccessException e) { tokenRefused = true; error = e.getMessage(); TokenStore.clear(this);
        } catch (Throwable t) { error = t.getMessage() != null ? t.getMessage() : t.toString(); }
        running = false;
        if (cpu.isHeld()) cpu.release();
        if (wifi.isHeld()) wifi.release();
        stopForeground(true);
        if (!stop) nm.notify(ID + 1, note(error == null ? "Game files ready. Tap to play." : error, false));
        stopSelf();
    }

    static String line() {
        long d = done, t = total, r = rate;
        if (t == 0) return status;
        String s = status + "  " + d / 1000000 + " of " + t / 1000000 + " MB";
        if (r > 0 && status.equals("Downloading")) s += String.format("  %.1f MB/s, %d min left", r / 1e6, (t - d) / r / 60 + 1);
        return s;
    }

    private Notification note(String text, boolean active) {
        Intent open = getPackageManager().getLaunchIntentForPackage(getPackageName());
        Notification.Builder b = new Notification.Builder(this, CHANNEL)
            .setContentTitle(getApplicationInfo().loadLabel(getPackageManager())).setContentText(text)
            .setSmallIcon(active ? android.R.drawable.stat_sys_download : android.R.drawable.stat_sys_download_done)
            .setOnlyAlertOnce(true).setOngoing(active).setAutoCancel(!active);
        if (open != null) b.setContentIntent(PendingIntent.getActivity(this, 0, open, PendingIntent.FLAG_IMMUTABLE));
        if (active) {
            b.setProgress(1000, total > 0 ? (int) (done * 1000 / total) : 0, total == 0);
            b.addAction(new Notification.Action.Builder(null, "Pause", PendingIntent.getForegroundService(this, 1,
                new Intent(this, DownloadService.class).setAction(PAUSE), PendingIntent.FLAG_IMMUTABLE)).build());
        }
        return b.build();
    }
}
