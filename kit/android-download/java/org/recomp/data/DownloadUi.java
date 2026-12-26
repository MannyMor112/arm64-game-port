package org.recomp.data;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.net.ConnectivityManager;
import android.net.Uri;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.text.InputType;
import android.widget.EditText;
import java.io.File;

/* What a start screen needs: begin(false) in onResume starts the first download by itself, begin(true) is the Download button,
 * and `changed` runs about twice a second while a download is active and once when it ends. */
public final class DownloadUi {
    private final Activity a; private final File dir; private final Runnable changed;
    private final Handler h = new Handler(Looper.getMainLooper());
    private Source data;
    private boolean asked, was, open;

    public DownloadUi(Activity a, File dir, Runnable changed) {
        this.a = a; this.dir = dir; this.changed = changed;
        try { data = DownloadService.source(a); } catch (Exception e) { data = null; }
    }
    public boolean available() { return data != null && !data.files().isEmpty(); }
    public Source source() { return data; }
    public boolean running() { return DownloadService.running; }
    public boolean complete() { return available() && Source.complete(data, dir); }
    /* text for the status line, or null if there is nothing to say */
    public String status() {
        if (DownloadService.running) return DownloadService.line() + "\nYou can leave the app; the download goes on.";
        if (DownloadService.error != null && !complete()) return "Download stopped: " + DownloadService.error;
        return null;
    }

    public void resume() { open = true; h.removeCallbacks(tick); tick.run(); }
    public void pause() { open = false; h.removeCallbacks(tick); }
    private final Runnable tick = new Runnable() {
        @Override public void run() {
            boolean r = DownloadService.running;
            if (r || was) changed.run();
            was = r;
            if (open) h.postDelayed(this, 500);
        }
    };

    public void stop() { DownloadService.stop = true; }
    public void begin(boolean pressed) {
        if (!available() || running() || complete() || (!pressed && (asked || DownloadService.error != null))) return;
        asked = true;
        if (Build.VERSION.SDK_INT >= 33 && a.checkSelfPermission("android.permission.POST_NOTIFICATIONS") != 0)
            a.requestPermissions(new String[] { "android.permission.POST_NOTIFICATIONS" }, 7001);   /* works without, only unseen */
        long mb = data.packedLeft(dir) / 1000000;
        ConnectivityManager cm = a.getSystemService(ConnectivityManager.class);
        boolean metered = cm != null && cm.isActiveNetworkMetered();
        if (metered || (!pressed && !data.needsToken()))
            new AlertDialog.Builder(a).setTitle("Download the game files?")
                .setMessage(mb + " MB." + (metered ? " This connection is metered, it may use mobile data." : " It goes on in the background."))
                .setPositiveButton("Download", (d, w) -> token()).setNegativeButton("Not now", null).show();
        else token();
    }

    private void token() {
        if (!data.needsToken() || (TokenStore.get(a) != null && !DownloadService.tokenRefused)) { go(); return; }
        if (data instanceof GogData) { GogLogin.show(a, (GogData) data, ok -> { if (ok) { DownloadService.tokenRefused = false; go(); } else changed.run(); }); return; }
        GameData zip = (GameData) data;
        EditText e = new EditText(a);
        e.setHint("github_pat_..."); e.setSingleLine(true);
        e.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_PASSWORD);
        if (Build.VERSION.SDK_INT >= 26) e.setImportantForAutofill(android.view.View.IMPORTANT_FOR_AUTOFILL_NO);
        AlertDialog d = new AlertDialog.Builder(a).setTitle("Access token needed").setMessage(zip.tokenHelp).setView(e)
            .setPositiveButton("Download", (x, w) -> {
                String t = e.getText().toString().trim();
                if (t.isEmpty()) return;
                try { TokenStore.put(a, t); DownloadService.tokenRefused = false; go(); }
                catch (Exception ex) { DownloadService.error = "cannot store the token: " + ex; changed.run(); }
            }).setNegativeButton("Cancel", null).setNeutralButton("Create token", null).create();
        d.show();
        /* opens the browser and leaves the dialog in place for the paste */
        d.getButton(AlertDialog.BUTTON_NEUTRAL).setOnClickListener(v -> {
            try { a.startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(zip.tokenUrl))); } catch (Exception ex) { d.setMessage(zip.tokenUrl); }
        });
    }
    private void go() { DownloadService.error = null; DownloadService.start(a, dir); was = true; }
}
