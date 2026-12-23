package com.example.game;

import android.content.Intent;
import android.graphics.Color;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.system.Os;
import android.util.DisplayMetrics;
import android.view.KeyEvent;
import android.widget.RelativeLayout;
import java.io.BufferedReader;
import java.io.File;
import java.io.FileReader;
import java.util.ArrayList;
import java.util.List;
import org.libsdl.app.SDLActivity;

/**
 * Alien Arena 7.71.3, recompiled from the shipped x86-64 Debian binary (projects/alien-arena), in-app model:
 * libalienarena.so (lifted image at 0x2000000000, exports SDL_main + 2 JNI calls) runs on SDL's thread inside this
 * process. The game's Xlib/GLX calls are implemented on native SDL2, its desktop OpenGL goes through gl4es to the
 * phone's GLES. Own process (":game") so the game's exit() does not take the launcher and log viewer with it.
 */
public class AAActivity extends SDLActivity {
    static native void nativeInput(int type, int a, int b);
    static native int nativeGrabbed();

    final Handler ui = new Handler(Looper.getMainLooper());
    TouchLayer touch;
    int surfW, surfH;

    @Override
    protected String[] getLibraries() {
        return new String[] { "SDL2", "alienarena" };
    }

    void computeSize() {
        DisplayMetrics m = new DisplayMetrics();
        getWindowManager().getDefaultDisplay().getRealMetrics(m);
        int w = Math.max(m.widthPixels, m.heightPixels), h = Math.min(m.widthPixels, m.heightPixels);
        Intent i = getIntent();
        int s = i != null ? Math.max(1, i.getIntExtra("scale", 1)) : 1;
        surfW = w / s; surfH = h / s;
    }

    @Override
    protected String[] getArguments() {
        if (surfW == 0) computeSize();
        List<String> a = new ArrayList<>();
        for (String s : ("+set gl_mode -1 +set vid_width " + surfW + " +set vid_height " + surfH + " +set vid_fullscreen 0").split(" ")) a.add(s);
        Intent i = getIntent();
        // launcher "UI size": font sizes as a fraction of the render height (the game's auto size is h/48 for menus,
        // h/65 HUD, h/52 console, h/45 centre prints; it clamps to 8..48 px, centre 16..64). +set is re-applied after
        // config.cfg (Qcommon_Init: Cbuf_AddEarlyCommands(true)), so these win over saved values.
        int ui = i != null ? i.getIntExtra("ui", 1) : 1;
        if (ui > 0) {
            float[] d = ui == 1 ? new float[]{27f, 40f, 32f, 30f} : new float[]{20f, 30f, 26f, 22f};
            String[] v = {"fnt_menu_size", "fnt_game_size", "fnt_console_size", "fnt_center_size"};
            for (int k = 0; k < 4; k++) { a.add("+set"); a.add(v[k]); a.add(String.valueOf(Math.round(surfH / d[k]))); }
        }
        // Damage effects: the game's "pain distortion fx" (Options > Video) defaults to on and hides the view for about a second
        // per hit. First start only: default it to off (= light tint, src/gl_thunks.c); after that config.cfg decides.
        if (!configHas("cl_paindist")) { a.add("+set"); a.add("cl_paindist"); a.add("0"); }
        String extra = i != null ? i.getStringExtra("args") : null;
        if (extra != null && !extra.isEmpty()) for (String s : extra.split(" ")) a.add(s);
        return a.toArray(new String[0]);
    }

    /** true if the game's saved config.cfg already contains this cvar */
    boolean configHas(String cvar) {
        try (BufferedReader br = new BufferedReader(new FileReader(new File(getFilesDir(), ".local/share/cor-games/arena/config.cfg")))) {
            String l;
            while ((l = br.readLine()) != null) if (l.startsWith("set " + cvar + " ")) return true;
        } catch (java.io.IOException ignored) { }
        return false;
    }

    float lookSpeed() { Intent i = getIntent(); return i != null ? i.getFloatExtra("look", 2.0f) : 2.0f; }

    static String probeWindow() {
        final long lo = 0x2000000000L, hi = 0x2500000000L;   // aa image (+197 MB BSS), import vectors, thunks
        StringBuilder bad = new StringBuilder();
        int n = 0;
        try (BufferedReader br = new BufferedReader(new FileReader("/proc/self/maps"))) {
            String l;
            while ((l = br.readLine()) != null) {
                n++;
                int d = l.indexOf('-'), s = l.indexOf(' ');
                if (d <= 0 || s <= d) continue;
                long x = Long.parseUnsignedLong(l.substring(0, d), 16), y = Long.parseUnsignedLong(l.substring(d + 1, s), 16);
                if (y > lo && x < hi) bad.append("  CONFLICT ").append(l).append('\n');
            }
        } catch (Throwable t) {
            return "ART_WINDOW_CHECK error " + t;
        }
        return bad.length() == 0 ? "ART_WINDOW_CHECK [0x2000000000,0x2500000000) FREE (" + n + " VMAs)"
                                 : "ART_WINDOW_CHECK OVERLAP\n" + bad;
    }

    @Override
    protected void onCreate(Bundle b) {
        File dir = getFilesDir();
        File logf = new File(dir, "aa.log");
        computeSize();
        try {
            File prev = new File(dir, "aa.prev.log");
            if (logf.exists()) { prev.delete(); logf.renameTo(prev); }
            Os.setenv("HOME", dir.getAbsolutePath(), true);
            new File(dir, ".local/share").mkdirs();                // the game's mkdir is not recursive
            Os.setenv("AA_DATADIR", new File(dir, "data").getAbsolutePath(), true);
            Os.setenv("TMPDIR", getCacheDir().getAbsolutePath(), true);
            Os.setenv("LANG", "C", true);
            Os.setenv("LC_ALL", "C", true);
            Os.setenv("RECOMP_LOG_FILE", logf.getAbsolutePath(), true);
            Os.setenv("ALSOFT_DRIVERS", "opensl", true);
            LogActivity.jlog(logf, "--- AAActivity pid=" + android.os.Process.myPid() + " sdk=" + Build.VERSION.SDK_INT
                + " model=" + Build.MODEL + " surface=" + surfW + "x" + surfH + " args=" + String.join(" ", getArguments()) + " ---");
            LogActivity.jlog(logf, probeWindow());
            Os.setenv("RECOMP_EARLY", "1", true);
            final Thread.UncaughtExceptionHandler prevH = Thread.getDefaultUncaughtExceptionHandler();
            Thread.setDefaultUncaughtExceptionHandler((th, ex) -> {
                LogActivity.jlog(logf, "JAVA CRASH in thread " + th.getName() + ": " + android.util.Log.getStackTraceString(ex));
                if (prevH != null) prevH.uncaughtException(th, ex);
            });
            for (String lib : getLibraries()) {
                LogActivity.jlog(logf, "loadLibrary(" + lib + ") ...");
                System.loadLibrary(lib);
                LogActivity.jlog(logf, "loadLibrary(" + lib + ") OK");
            }
        } catch (Throwable t) {
            LogActivity.jlog(logf, "AAActivity pre-init error: " + android.util.Log.getStackTraceString(t));
        }
        super.onCreate(b);
        LogActivity.jlog(logf, "SDLActivity.onCreate done (layout=" + (mLayout != null) + " surface=" + (mSurface != null) + ")");
        if (mLayout == null || mSurface == null) return;   // SDL showed its own error dialog

        try {   // ask for the panel's fastest mode at the current resolution (Android defaults games to 60 Hz)
            android.view.Display d = getWindowManager().getDefaultDisplay();
            android.view.Display.Mode cur = d.getMode(), best = cur;
            for (android.view.Display.Mode md : d.getSupportedModes())
                if (md.getPhysicalWidth() == cur.getPhysicalWidth() && md.getPhysicalHeight() == cur.getPhysicalHeight()
                        && md.getRefreshRate() > best.getRefreshRate()) best = md;
            android.view.WindowManager.LayoutParams wl = getWindow().getAttributes();
            wl.preferredDisplayModeId = best.getModeId();
            getWindow().setAttributes(wl);
            LogActivity.jlog(logf, "display mode: requested " + best.getRefreshRate() + " Hz (was " + cur.getRefreshRate() + " Hz)");
        } catch (Throwable t) {
            LogActivity.jlog(logf, "display mode request failed: " + t);
        }
        DisplayMetrics m = new DisplayMetrics();
        getWindowManager().getDefaultDisplay().getRealMetrics(m);
        if (surfW < Math.max(m.widthPixels, m.heightPixels)) {
            mSurface.getHolder().setFixedSize(surfW, surfH);   // render below native resolution; the display scaler upsamples
            LogActivity.jlog(logf, "surface fixed size " + surfW + "x" + surfH);
        }
        mLayout.setBackgroundColor(Color.BLACK);
        touch = new TouchLayer(this);
        mLayout.addView(touch, new RelativeLayout.LayoutParams(-1, -1));
        // targetSdk 36 on Android 16+: KEYCODE_BACK is no longer delivered, and without a callback Back would close the game
        if (Build.VERSION.SDK_INT >= 33)
            getOnBackInvokedDispatcher().registerOnBackInvokedCallback(
                android.window.OnBackInvokedDispatcher.PRIORITY_DEFAULT, this::backAsEscape);
    }

    boolean kbdShown;
    void toggleKeyboard() {
        kbdShown = !kbdShown;
        if (kbdShown) SDLActivity.showTextInput(0, 0, 1, 1);
        else {
            android.view.inputmethod.InputMethodManager imm =
                (android.view.inputmethod.InputMethodManager) getSystemService(INPUT_METHOD_SERVICE);
            if (imm != null && mSurface != null) imm.hideSoftInputFromWindow(mSurface.getWindowToken(), 0);
        }
    }

    /** Android Back = Escape (game menu) */
    void backAsEscape() {
        nativeInput(0, 0xff1b, 1);
        ui.postDelayed(() -> nativeInput(0, 0xff1b, 0), 80);
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent e) {
        if (e.getKeyCode() == KeyEvent.KEYCODE_BACK) {      // Android 15 and older; newer: OnBackInvokedCallback in onCreate
            if (e.getAction() == KeyEvent.ACTION_DOWN && e.getRepeatCount() == 0) backAsEscape();
            return true;
        }
        return super.dispatchKeyEvent(e);
    }
}
