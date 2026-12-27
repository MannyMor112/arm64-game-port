package org.recomp.tmnt2;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Intent;
import android.os.IBinder;

/* Does nothing but exist: a process with a visible notification is not closed when the player looks at another app. Same process as the game (W76).
 * Manifest: <service android:name=".GameService" android:exported="false" android:process=":game" /> and FOREGROUND_SERVICE, POST_NOTIFICATIONS (targetSdk 33; from 34 on a service type is needed).
 * GameActivity.onResume: startForegroundService(...) in try/catch; onPause: stopService(...) after 30 minutes, so that the phone gets the memory back in the end. */
public class GameService extends Service {
    @Override public IBinder onBind(Intent i) { return null; }
    @Override
    public int onStartCommand(Intent i, int flags, int id) {
        NotificationChannel c = new NotificationChannel("game", "Game running", NotificationManager.IMPORTANCE_LOW);
        getSystemService(NotificationManager.class).createNotificationChannel(c);
        Intent back = new Intent(this, GameActivity.class).addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP | Intent.FLAG_ACTIVITY_NEW_TASK);
        startForeground(2, new Notification.Builder(this, "game").setSmallIcon(android.R.drawable.ic_media_pause).setContentTitle("The game is running")
            .setContentText("Tap to go back to the game").setOngoing(true)
            .setContentIntent(PendingIntent.getActivity(this, 0, back, PendingIntent.FLAG_IMMUTABLE)).build());
        return START_NOT_STICKY;
    }
    /* swiped away from the list of recent apps: the player is done */
    @Override public void onTaskRemoved(Intent i) { stopSelf(); android.os.Process.killProcess(android.os.Process.myPid()); }
}
