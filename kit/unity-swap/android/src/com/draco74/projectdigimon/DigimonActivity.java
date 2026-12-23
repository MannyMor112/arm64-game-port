package com.draco74.projectdigimon;

import android.app.Activity;
import android.app.ActivityManager;
import android.app.ApplicationExitInfo;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Intent;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.content.res.Configuration;
import android.graphics.Color;
import android.graphics.Typeface;
import android.os.Build;
import android.os.Bundle;
import android.os.SystemClock;
import android.util.Log;
import android.view.Gravity;
import android.view.InputDevice;
import android.view.KeyCharacterMap;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.Window;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import com.unity3d.player.IUnityPlayerLifecycleEvents;
import com.unity3d.player.UnityPlayer;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileWriter;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.io.PrintWriter;
import java.io.RandomAccessFile;
import java.util.List;

public class DigimonActivity extends Activity implements IUnityPlayerLifecycleEvents {
    private static final String TAG = "ProjectDigimon";
    protected UnityPlayer mUnityPlayer;
    private boolean unityStarted = false;
    private boolean started = false;
    private boolean resumed = false;
    private Process logcat;
    private long unityStartMs = 0L;

    private TextView statusText;
    private ProgressBar progressBar;
    private Button retryButton;

    private final ObbDownloader.Listener downloadListener = new ObbDownloader.Listener() {
        @Override
        public void onProgress(String status, int percent) {
            if (statusText != null) statusText.setText(status);
            if (progressBar != null) progressBar.setProgress(percent);
        }

        @Override
        public void onComplete(File obbFile) {
            logDiag("Game data ready in " + obbFile);
            startUnity();
        }

        @Override
        public void onError(String message) {
            logDiag("OBB download error: " + message);
            if (statusText != null) statusText.setText("Download paused/failed:\n" + message + "\n\nTap Retry to resume.");
            if (retryButton != null) retryButton.setVisibility(View.VISIBLE);
        }
    };

    private void logDiag(String msg) {
        Log.i(TAG, msg);
        try {
            File dir = getExternalFilesDir(null);
            if (dir != null) {
                File f = new File(dir, "digimon-boot.log");
                try (PrintWriter pw = new PrintWriter(new FileWriter(f, true))) {
                    pw.println(System.currentTimeMillis() + " " + msg);
                }
            }
        } catch (Throwable ignored) {}
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        requestWindowFeature(Window.FEATURE_NO_TITLE);
        super.onCreate(savedInstanceState);
        current = this;

        final Thread.UncaughtExceptionHandler prev = Thread.getDefaultUncaughtExceptionHandler();
        Thread.setDefaultUncaughtExceptionHandler((t, e) -> {
            logDiag("UNCAUGHT in " + t.getName() + ": " + Log.getStackTraceString(e));
            if (prev != null) prev.uncaughtException(t, e);
        });

        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        hideSystemUi();

        String crash = previousCrashReport();
        startLogCapture();
        if (crash != null) {
            crashScreen = true;
            showCrashUi(crash);
        } else {
            launch();
        }
    }

    private boolean crashScreen = false;

    private void launch() {
        crashScreen = false;
        if (ObbDownloader.isObbReady(this)) {
            logDiag("Game data present, launching Unity");
            startUnity();
        } else {
            logDiag("Game data missing, starting background download service");
            if (Build.VERSION.SDK_INT >= 33
                    && checkSelfPermission("android.permission.POST_NOTIFICATIONS") != PackageManager.PERMISSION_GRANTED) {
                requestPermissions(new String[] { "android.permission.POST_NOTIFICATIONS" }, 1001);
            }
            showDownloaderUi();
            beginDownload();
        }
    }

    private File logFile(String name) {
        return new File(getExternalFilesDir(null), name);
    }

    /** Stream this process's logcat to disk so a native crash leaves evidence behind. */
    private void startLogCapture() {
        try {
            File cur = logFile("unity-log.txt");
            File prev = logFile("unity-log-prev.txt");
            if (cur.exists()) { prev.delete(); cur.renameTo(prev); }
            logcat = Runtime.getRuntime().exec(new String[] {
                    "logcat", "-v", "time", "--pid=" + android.os.Process.myPid(), "-f", cur.getAbsolutePath() });
        } catch (Throwable t) {
            Log.w(TAG, "log capture unavailable", t);
        }
    }

    /** Null unless the previous run died abnormally and has not been reported yet. */
    private String previousCrashReport() {
        if (Build.VERSION.SDK_INT < 30) return null;
        try {
            ActivityManager am = (ActivityManager) getSystemService(ACTIVITY_SERVICE);
            List<ApplicationExitInfo> infos = am.getHistoricalProcessExitReasons(getPackageName(), 0, 1);
            if (infos.isEmpty()) return null;
            ApplicationExitInfo x = infos.get(0);
            long seen = getPreferences(MODE_PRIVATE).getLong("lastExitSeen", 0L);
            if (x.getTimestamp() <= seen) return null;
            getPreferences(MODE_PRIVATE).edit().putLong("lastExitSeen", x.getTimestamp()).apply();
            int r = x.getReason();
            if (r != ApplicationExitInfo.REASON_CRASH && r != ApplicationExitInfo.REASON_CRASH_NATIVE
                    && r != ApplicationExitInfo.REASON_ANR && r != ApplicationExitInfo.REASON_LOW_MEMORY
                    && r != ApplicationExitInfo.REASON_SIGNALED) return null;
            PackageInfo pi = getPackageManager().getPackageInfo(getPackageName(), 0);
            if (x.getTimestamp() < pi.lastUpdateTime) return null; // crash belongs to an older build
            StringBuilder sb = new StringBuilder();
            sb.append("The last run crashed. Tap Copy and send this.\n\n");
            sb.append("build ").append(pi.versionName).append("  ").append(Build.MODEL)
              .append("  Android ").append(Build.VERSION.RELEASE).append('\n');
            sb.append("reason=").append(r).append(" status=").append(x.getStatus())
              .append(" pss=").append(x.getPss() / 1024).append("MB rss=").append(x.getRss() / 1024)
              .append("MB\n").append(x.getDescription()).append("\n\n--- unity log (end) ---\n");
            sb.append(tail(logFile("unity-log.txt"), 14000));
            sb.append("\n--- native trace ---\n").append(traceStrings(x, 10000));
            String report = sb.toString();
            try (FileWriter w = new FileWriter(logFile("last-crash.txt"))) { w.write(report); }
            return report;
        } catch (Throwable t) {
            Log.w(TAG, "no exit info", t);
            return null;
        }
    }

    private static String tail(File f, int max) {
        try (RandomAccessFile r = new RandomAccessFile(f, "r")) {
            long from = Math.max(0L, r.length() - max);
            r.seek(from);
            byte[] b = new byte[(int) (r.length() - from)];
            r.readFully(b);
            return new String(b, "UTF-8");
        } catch (Throwable t) {
            return "(no log: " + t + ")";
        }
    }

    /** Native tombstones arrive as protobuf; the readable strings (signal, frames) are what matter. */
    private static String traceStrings(ApplicationExitInfo x, int max) {
        StringBuilder out = new StringBuilder();
        try (InputStream in = x.getTraceInputStream()) {
            if (in == null) return "(none)";
            StringBuilder run = new StringBuilder();
            byte[] buf = new byte[8192];
            int n;
            while (out.length() < max && (n = in.read(buf)) > 0) {
                for (int i = 0; i < n; i++) {
                    char c = (char) (buf[i] & 0xff);
                    if (c >= 32 && c < 127) { run.append(c); continue; }
                    if (run.length() >= 4) out.append(run).append('\n');
                    run.setLength(0);
                }
            }
        } catch (Throwable t) {
            out.append("(trace unavailable: ").append(t).append(')');
        }
        return out.length() > max ? out.substring(0, max) : out.toString();
    }

    private void showDownloaderUi() {
        LinearLayout layout = new LinearLayout(this);
        layout.setOrientation(LinearLayout.VERTICAL);
        layout.setGravity(Gravity.CENTER);
        layout.setBackgroundColor(Color.parseColor("#0D1117"));
        int pad = (int) (32 * getResources().getDisplayMetrics().density);
        layout.setPadding(pad, pad, pad, pad);

        TextView title = new TextView(this);
        title.setText("Project Digimon Rumble Arena");
        title.setTextColor(Color.WHITE);
        title.setTextSize(22f);
        title.setGravity(Gravity.CENTER);
        layout.addView(title);

        statusText = new TextView(this);
        statusText.setText("Preparing background download...");
        statusText.setTextColor(Color.parseColor("#C9D1D9"));
        statusText.setTextSize(15f);
        statusText.setGravity(Gravity.CENTER);
        LinearLayout.LayoutParams stLp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        stLp.topMargin = pad / 2;
        layout.addView(statusText, stLp);

        progressBar = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        progressBar.setMax(100);
        progressBar.setProgress(0);
        LinearLayout.LayoutParams pbLp = new LinearLayout.LayoutParams(
                (int) (360 * getResources().getDisplayMetrics().density),
                LinearLayout.LayoutParams.WRAP_CONTENT);
        pbLp.topMargin = pad / 2;
        layout.addView(progressBar, pbLp);

        TextView hint = new TextView(this);
        hint.setText("You can switch apps or lock your screen — download continues in the background.");
        hint.setTextColor(Color.parseColor("#8B949E"));
        hint.setTextSize(12.5f);
        hint.setGravity(Gravity.CENTER);
        LinearLayout.LayoutParams hLp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        hLp.topMargin = pad / 3;
        layout.addView(hint, hLp);

        retryButton = new Button(this);
        retryButton.setText("Retry Download");
        retryButton.setVisibility(View.GONE);
        retryButton.setOnClickListener(v -> beginDownload());
        LinearLayout.LayoutParams btnLp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        btnLp.topMargin = pad / 2;
        layout.addView(retryButton, btnLp);

        setContentView(layout);
    }

    private void beginDownload() {
        if (retryButton != null) retryButton.setVisibility(View.GONE);
        ObbDownloadService.setListener(downloadListener);
        if (!ObbDownloadService.isRunning()) {
            ObbDownloadService.start(this);
        }
    }

    private void startUnity() {
        if (unityStarted) return;
        unityStarted = true;
        unityStartMs = SystemClock.uptimeMillis();
        ObbDownloadService.setListener(null);
        try {
            logDiag("Starting UnityPlayer");
            mUnityPlayer = new UnityPlayer(this, this);

            FrameLayout root = new GameFrame(this);
            root.setBackgroundColor(Color.BLACK);
            root.addView(mUnityPlayer, new FrameLayout.LayoutParams(
                    FrameLayout.LayoutParams.MATCH_PARENT,
                    FrameLayout.LayoutParams.MATCH_PARENT, Gravity.CENTER));

            overlay = new TouchControlsView(this, new TouchControlsView.KeySink() {
              @Override public void openPortMenu() { showPortMenu(); }
              @Override public void sendKey(int keyCode, boolean down) {
                long now = SystemClock.uptimeMillis();
                // Unity's NewInput::ProcessEvent ignores events whose device/source is not a keyboard.
                KeyEvent ev = new KeyEvent(now, now,
                        down ? KeyEvent.ACTION_DOWN : KeyEvent.ACTION_UP,
                        keyCode, 0, 0, KeyCharacterMap.VIRTUAL_KEYBOARD, 0, 0,
                        InputDevice.SOURCE_KEYBOARD);
                if (mUnityPlayer != null) {
                    mUnityPlayer.injectEvent(ev);
                }
              }
            });
            applyFightMode();
            root.addView(overlay, new FrameLayout.LayoutParams(
                    FrameLayout.LayoutParams.MATCH_PARENT,
                    FrameLayout.LayoutParams.MATCH_PARENT));

            setContentView(root);
            mUnityPlayer.requestFocus();
            // Started late (after a download): replay lifecycle callbacks Unity missed.
            if (started) mUnityPlayer.onStart();
            if (resumed) {
                mUnityPlayer.onResume();
                mUnityPlayer.windowFocusChanged(hasWindowFocus());
            }
        } catch (Throwable t) {
            unityStarted = false;
            String trace = Log.getStackTraceString(t);
            logDiag("startUnity FAILED:\n" + trace);
            showCrashUi("Startup error:\n\n" + trace);
        }
    }

    /** The game's UI is laid out for 16:9 and cropped on wider phones: keep the first child (Unity) at 16:9, centred. */
    private static final class GameFrame extends FrameLayout {
        GameFrame(android.content.Context c) { super(c); }
        @Override protected void onMeasure(int ws, int hs) {
            int w = MeasureSpec.getSize(ws), h = MeasureSpec.getSize(hs);
            if (getChildCount() > 0 && w > 0 && h > 0) {
                android.view.ViewGroup.LayoutParams lp = getChildAt(0).getLayoutParams();
                lp.width = Math.min(w, h * 16 / 9);
                lp.height = Math.min(h, w * 9 / 16);
            }
            super.onMeasure(ws, hs);
        }
    }

    private TouchControlsView overlay;
    private static DigimonActivity current;
    private static Boolean fightMode; // null until the game side has reported (then the stick stays)

    /** Called by PortBridge.dll from Unity's main thread. */
    public static void setFightMode(boolean fight) {
        fightMode = fight;
        DigimonActivity a = current;
        if (a != null) a.runOnUiThread(a::applyFightMode);
    }

    private void applyFightMode() {
        if (overlay != null && fightMode != null) overlay.setFightMode(fightMode);
    }

    private android.app.AlertDialog portMenu;

    private void showPortMenu() {
        if (portMenu != null && portMenu.isShowing()) return;
        portMenu = new android.app.AlertDialog.Builder(this)
                .setTitle("Port menu")
                .setItems(new String[] { "Copy log", "Share log", "Quit game", "Back to game" }, (d, which) -> {
                    if (which == 0) copyLog(currentLog(30000));
                    else if (which == 1) shareLog(currentLog(30000));
                    else if (which == 2) finishAndRemoveTask();
                })
                .setOnDismissListener(d -> hideSystemUi())
                .show();
    }

    private String currentLog(int max) {
        StringBuilder sb = new StringBuilder();
        try {
            PackageInfo pi = getPackageManager().getPackageInfo(getPackageName(), 0);
            sb.append("build ").append(pi.versionName).append("  ").append(Build.MODEL)
              .append("  Android ").append(Build.VERSION.RELEASE).append('\n');
        } catch (PackageManager.NameNotFoundException ignored) {}
        sb.append("pss=").append(android.os.Debug.getPss() / 1024).append("MB fight=").append(fightMode).append("\n\n");
        // The saved file has the whole run; the live buffer has the newest lines in case the file lags behind.
        java.util.LinkedHashSet<String> lines = new java.util.LinkedHashSet<>();
        try (InputStream in = new java.io.FileInputStream(logFile("unity-log.txt"))) { addLogLines(in, lines); }
        catch (Throwable t) { lines.add("(no saved log: " + t + ")"); }
        try {
            Process p = Runtime.getRuntime().exec(new String[] {
                    "logcat", "-d", "-v", "time", "--pid=" + android.os.Process.myPid(), "-t", "3000" });
            try (InputStream in = p.getInputStream()) { addLogLines(in, lines); }
        } catch (Throwable t) { lines.add("(no live log: " + t + ")"); }
        StringBuilder log = new StringBuilder();
        for (String l : lines) log.append(l).append('\n');
        int head = max / 4;
        if (log.length() > max) log.replace(head, log.length() - (max - head), "\n[...]\n");
        return sb.append(log).toString();
    }

    /** Android window/driver chatter that would otherwise fill the whole log. */
    private static final java.util.regex.Pattern NOISE = java.util.regex.Pattern.compile(
            " [VDIW]/(InsetsController|VRI\\[|ViewRootImpl|SV\\[|HWUI|HardwareRenderer|InputTransport|ImeTracker|InputMethod"
            + "|GraphicsEnvironment|nativeloader|IDS_TAG|DecorView|WindowOnBack|BLASTBufferQueue|BufferQueue|SurfaceView"
            + "|SurfaceComposer|CompatChange|InteractionJank|NativeCustomFreq|View |Dialog|Choreographer|DisplayManager)");

    private static void addLogLines(InputStream in, java.util.Set<String> out) throws java.io.IOException {
        BufferedReader r = new BufferedReader(new InputStreamReader(in, "UTF-8"));
        for (String l; (l = r.readLine()) != null; ) {
            if (NOISE.matcher(l).find()) continue;
            out.add(l.length() > 400 ? l.substring(0, 400) + "..." : l);
        }
    }

    private void copyLog(String text) {
        ClipboardManager cm = (ClipboardManager) getSystemService(CLIPBOARD_SERVICE);
        if (cm == null) return;
        cm.setPrimaryClip(ClipData.newPlainText("DigimonLog", text));
        Toast.makeText(this, "Log copied", Toast.LENGTH_SHORT).show();
    }

    private void shareLog(String text) {
        startActivity(Intent.createChooser(new Intent(Intent.ACTION_SEND).setType("text/plain")
                .putExtra(Intent.EXTRA_TEXT, text), "Share log"));
    }

    private void showCrashUi(String details) {
        LinearLayout outer = new LinearLayout(this);
        outer.setOrientation(LinearLayout.VERTICAL);
        outer.setBackgroundColor(Color.parseColor("#0D1117"));
        int pad = (int) (16 * getResources().getDisplayMetrics().density);
        outer.setPadding(pad, pad, pad, pad);

        LinearLayout bar = new LinearLayout(this);
        bar.setOrientation(LinearLayout.HORIZONTAL);
        Button copyBtn = new Button(this);
        copyBtn.setText("Copy Crash Log");
        copyBtn.setOnClickListener(v -> {
            ClipboardManager cm = (ClipboardManager) getSystemService(CLIPBOARD_SERVICE);
            if (cm != null) {
                cm.setPrimaryClip(ClipData.newPlainText("DigimonCrashLog", details));
                Toast.makeText(this, "Copied to clipboard", Toast.LENGTH_SHORT).show();
            }
        });
        bar.addView(copyBtn);
        if (mUnityPlayer == null) {
            Button playBtn = new Button(this);
            playBtn.setText("Continue to Game");
            playBtn.setOnClickListener(v -> launch());
            bar.addView(playBtn);
        }
        outer.addView(bar);

        ScrollView sv = new ScrollView(this);
        TextView tv = new TextView(this);
        tv.setText(details);
        tv.setTextColor(Color.parseColor("#FF7B72"));
        tv.setTextSize(11f);
        tv.setTypeface(Typeface.MONOSPACE);
        sv.addView(tv);
        outer.addView(sv, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, 0, 1f));
        setContentView(outer);
    }

    private void hideSystemUi() {
        View decor = getWindow().getDecorView();
        decor.setSystemUiVisibility(
                View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                        | View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                        | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                        | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                        | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                        | View.SYSTEM_UI_FLAG_FULLSCREEN);
    }

    @Override public void onUnityPlayerUnloaded() { moveTaskToBack(true); }
    @Override public void onUnityPlayerQuitted() {
        if (SystemClock.uptimeMillis() - unityStartMs < 20000L) {
            String logs = captureUnityLogs();
            logDiag("Unity exited early:\n" + logs);
            runOnUiThread(() -> showCrashUi("Unity exited during startup. Logcat:\n\n" + logs));
            return;
        }
        finish();
    }

    private String captureUnityLogs() {
        StringBuilder sb = new StringBuilder();
        try {
            int pid = android.os.Process.myPid();
            Process p = Runtime.getRuntime().exec(new String[] {
                    "logcat", "-d", "-v", "brief", "--pid=" + pid, "-t", "120"
            });
            try (BufferedReader br = new BufferedReader(new InputStreamReader(p.getInputStream()))) {
                String line;
                while ((line = br.readLine()) != null) {
                    sb.append(line).append('\n');
                }
            }
        } catch (Throwable t) {
            sb.append("logcat capture failed: ").append(t);
        }
        return sb.length() > 0 ? sb.toString() : "(no logcat lines)";
    }

    @Override protected void onNewIntent(Intent intent) { setIntent(intent); if (mUnityPlayer != null) mUnityPlayer.newIntent(intent); }
    @Override protected void onDestroy() { if (current == this) current = null; ObbDownloadService.setListener(null); if (mUnityPlayer != null) mUnityPlayer.destroy(); super.onDestroy(); }
    @Override protected void onStop() { super.onStop(); started = false; if (!unityStarted) ObbDownloadService.setListener(null); if (mUnityPlayer != null) mUnityPlayer.onStop(); }
    @Override protected void onStart() {
        super.onStart();
        boolean unityExisted = mUnityPlayer != null;
        started = true;
        if (!unityStarted) {
            if (crashScreen) {
                return;
            } else if (ObbDownloader.isObbReady(this)) {
                startUnity();
            } else {
                ObbDownloadService.setListener(downloadListener);
            }
        }
        if (unityExisted) mUnityPlayer.onStart();
    }
    @Override protected void onPause() { super.onPause(); resumed = false; if (mUnityPlayer != null) mUnityPlayer.onPause(); }
    @Override protected void onResume() { super.onResume(); resumed = true; hideSystemUi(); if (mUnityPlayer != null) mUnityPlayer.onResume(); }
    @Override public void onLowMemory() { super.onLowMemory(); if (mUnityPlayer != null) mUnityPlayer.lowMemory(); }
    @Override public void onTrimMemory(int level) { super.onTrimMemory(level); if (level == TRIM_MEMORY_RUNNING_CRITICAL && mUnityPlayer != null) mUnityPlayer.lowMemory(); }
    @Override public void onConfigurationChanged(Configuration newConfig) { super.onConfigurationChanged(newConfig); if (mUnityPlayer != null) mUnityPlayer.configurationChanged(newConfig); }
    @Override public void onWindowFocusChanged(boolean hasFocus) { super.onWindowFocusChanged(hasFocus); if (hasFocus) hideSystemUi(); if (mUnityPlayer != null) mUnityPlayer.windowFocusChanged(hasFocus); }
    @Override public boolean dispatchKeyEvent(KeyEvent event) {
        if (event.getKeyCode() == KeyEvent.KEYCODE_BACK && mUnityPlayer != null) { // Android back gesture; the game itself ignores it
            if (event.getAction() == KeyEvent.ACTION_UP) showPortMenu();
            return true;
        }
        if (mUnityPlayer != null && event.getAction() == KeyEvent.ACTION_MULTIPLE) return mUnityPlayer.injectEvent(event); return super.dispatchKeyEvent(event); }
    @Override public boolean onKeyUp(int keyCode, KeyEvent event) { return mUnityPlayer != null ? mUnityPlayer.onKeyUp(keyCode, event) : super.onKeyUp(keyCode, event); }
    @Override public boolean onKeyDown(int keyCode, KeyEvent event) { return mUnityPlayer != null ? mUnityPlayer.onKeyDown(keyCode, event) : super.onKeyDown(keyCode, event); }
    @Override public boolean onTouchEvent(MotionEvent event) { return mUnityPlayer != null ? mUnityPlayer.onTouchEvent(event) : super.onTouchEvent(event); }
    @Override public boolean onGenericMotionEvent(MotionEvent event) { return mUnityPlayer != null ? mUnityPlayer.onGenericMotionEvent(event) : super.onGenericMotionEvent(event); }
}
