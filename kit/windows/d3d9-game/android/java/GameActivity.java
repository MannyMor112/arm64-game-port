package org.recomp.tmnt2;

import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.PowerManager;
import android.system.Os;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import java.io.File;
import java.util.ArrayList;
import org.libsdl.app.SDLActivity;

/* Runs the lifted game in this process (libSDL2.so + libgame.so). Touch controls and the first controller drive
 * pad 1; further controllers are pads 2 to 4, which join on the character select screen with Start. */
public class GameActivity extends SDLActivity {
    /* DirectInput button numbers as the PC game maps them (ReadMe: button 1 = weak attack ...) */
    static final int WEAK = 1, STRONG = 1 << 1, JUMP = 1 << 2, STAR = 1 << 3, DASH = 1 << 4, SWAP = 1 << 5,
        GUARD = 1 << 6, B8 = 1 << 7, B9 = 1 << 8, START = 1 << 9, INFO = 1 << 10, CAMERA = 1 << 11,
        UP = 1 << 16, DOWN = 1 << 17, LEFT = 1 << 18, RIGHT = 1 << 19, PAUSE = 1 << 24;
    static final int DIK_ESCAPE = 0x01;

    static native void nativePad(int pad, int buttons, float lx, float ly, float rx, float ry);
    static native void nativeKey(int dik, boolean down);

    static final class Pad { int device = -1, buttons, hat; float lx, ly, rx, ry; int trig; }
    private final ArrayList<Pad> pads = new ArrayList<>();      /* physical controllers, in order of first use */
    private final Pad touch = new Pad();
    private TouchView view;

    @Override protected String[] getLibraries() { return new String[] { "SDL2", "game" }; }
    @Override protected String[] getArguments() { return new String[0]; }
    /* Os.setenv for libraries that share the app's C library, SDL's own call for an emulator that translates ARM64 and gives the game a second one */
    private final java.util.HashMap<String, String> env = new java.util.HashMap<>();
    private void env(String k, String v) throws Exception { env.put(k, v); Os.setenv(k, v, true); }
    @Override public void loadLibraries() { super.loadLibraries(); for (String k : env.keySet()) nativeSetenv(k, env.get(k)); }

    @Override
    protected void onCreate(Bundle b) {
        File log = new File(getFilesDir(), "tmnt2.log");
        try {
            File dir = MainActivity.gameDir(this);
            env("HB_GAMEDIR", dir.getAbsolutePath());
            env("HB_LOGFILE", log.getAbsolutePath());
            env("W32_VERBOSE", "1");
            String mode = getIntent().getStringExtra("mode");
            if (mode != null) env("W32_WIDE", mode);
            env("HB_WATCHDOG", "0");
            if (getIntent().getBooleanExtra("safe", false)) env("W32_SAFE", "1");
            File extra = new File(getFilesDir(), "env.txt");                    /* debugging with adb: NAME=VALUE lines */
            if (extra.isFile()) for (String l : java.nio.file.Files.readAllLines(extra.toPath())) if (l.indexOf('=') > 0) env(l.substring(0, l.indexOf('=')), l.substring(l.indexOf('=') + 1));
            log.renameTo(new File(getFilesDir(), "tmnt2.previous.log"));      /* one run per file: the log screen shows the newest */
            LogActivity.jlog(log, "--- game start pid=" + android.os.Process.myPid() + " " + Build.MODEL
                + " Android " + Build.VERSION.RELEASE + " app " + getPackageManager().getPackageInfo(getPackageName(), 0).versionName
                + " mode " + mode + " ---");
        } catch (Throwable t) { LogActivity.jlog(log, "setup: " + t); }
        super.onCreate(b);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        WindowManager.LayoutParams wl = getWindow().getAttributes();       /* use the strip next to the camera hole too */
        wl.layoutInDisplayCutoutMode = Build.VERSION.SDK_INT >= 30 ? WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS
            : WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        getWindow().setAttributes(wl);
        health.run();
        ViewGroup content = findViewById(android.R.id.content);
        if (content != null) {
            view = new TouchView(this);
            content.addView(view, new ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        }
        hideBars();
    }

    /* what the phone itself does to the speed, next to the PERF lines of the game */
    private final Handler timer = new Handler(Looper.getMainLooper());
    private final Runnable health = new Runnable() {
        private String last = "";
        @Override public void run() {
            PowerManager pm = getSystemService(PowerManager.class);
            String s = "PHONE: display " + Math.round(getWindowManager().getDefaultDisplay().getRefreshRate()) + " Hz, heat level "
                + pm.getCurrentThermalStatus() + " of 6, power saving " + (pm.isPowerSaveMode() ? "on" : "off");
            if (!s.equals(last)) LogActivity.jlog(new File(getFilesDir(), "tmnt2.log"), last = s);
            timer.postDelayed(this, 5000);
        }
    };

    @Override public void onWindowFocusChanged(boolean f) { super.onWindowFocusChanged(f); if (f) hideBars(); }

    private void hideBars() {
        if (Build.VERSION.SDK_INT >= 30) {
            getWindow().setDecorFitsSystemWindows(false); getWindow().setNavigationBarColor(0);      /* or the bar's strip stays black after a return to the game */
            WindowInsetsController c = getWindow().getInsetsController();
            if (c != null) {
                c.hide(WindowInsets.Type.systemBars());
                c.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
            }
        } else getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
            | View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION);
    }

    @Override
    protected void onPause() {
        touch.buttons = 0; touch.lx = touch.ly = 0;
        for (Pad p : pads) { p.buttons = p.hat = p.trig = 0; p.lx = p.ly = p.rx = p.ry = 0; }
        if (view != null) view.reset();
        push();
        super.onPause();
    }

    /* Leaving the game ends its process, so the next start is a clean boot. */
    @Override
    protected void onDestroy() {
        timer.removeCallbacks(health);
        super.onDestroy();
        if (isFinishing()) android.os.Process.killProcess(android.os.Process.myPid());
    }

    void touchState(int buttons, float x, float y) {
        touch.buttons = buttons; touch.lx = x; touch.ly = y;
        push();
    }

    private void push() {
        int all = touch.buttons;
        for (int i = 0; i < 4; i++) {
            Pad p = i < pads.size() ? pads.get(i) : null;
            int b = p == null ? 0 : p.buttons | p.hat | p.trig;
            all |= b;
            float lx = p == null ? 0 : p.lx, ly = p == null ? 0 : p.ly;
            if (i == 0) {
                b |= touch.buttons;
                if (touch.lx != 0 || touch.ly != 0) { lx = touch.lx; ly = touch.ly; }
            }
            nativePad(i, b & 0xfffff, lx, ly, p == null ? 0 : p.rx, p == null ? 0 : p.ry);
        }
        nativeKey(DIK_ESCAPE, (all & PAUSE) != 0);      /* the PC game pauses only with the Esc key */
    }

    private Pad padFor(int device) {
        for (Pad p : pads) if (p.device == device) return p;
        for (Pad p : pads) if (InputDevice.getDevice(p.device) == null) { p.device = device; return p; }  /* reconnected */
        if (pads.size() >= 4) return null;
        Pad p = new Pad(); p.device = device; pads.add(p);
        if (view != null) view.setHidden(true);
        return p;
    }

    private static boolean isPad(int source) {
        return (source & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD
            || (source & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK;
    }

    private static int buttonFor(int key) {
        switch (key) {
            case KeyEvent.KEYCODE_BUTTON_X: return WEAK;
            case KeyEvent.KEYCODE_BUTTON_Y: return STRONG;
            case KeyEvent.KEYCODE_BUTTON_A: return JUMP;
            case KeyEvent.KEYCODE_BUTTON_B: return STAR;
            case KeyEvent.KEYCODE_BUTTON_R1: return DASH;
            case KeyEvent.KEYCODE_BUTTON_L1: return GUARD;
            case KeyEvent.KEYCODE_BUTTON_L2: return SWAP;
            case KeyEvent.KEYCODE_BUTTON_R2: return DASH;
            case KeyEvent.KEYCODE_BUTTON_START: return START | PAUSE;
            case KeyEvent.KEYCODE_BUTTON_SELECT: return INFO;
            case KeyEvent.KEYCODE_BUTTON_THUMBL: return INFO;
            case KeyEvent.KEYCODE_BUTTON_THUMBR: return CAMERA;
            case KeyEvent.KEYCODE_DPAD_UP: return UP;
            case KeyEvent.KEYCODE_DPAD_DOWN: return DOWN;
            case KeyEvent.KEYCODE_DPAD_LEFT: return LEFT;
            case KeyEvent.KEYCODE_DPAD_RIGHT: return RIGHT;
        }
        return 0;
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent e) {
        int key = e.getKeyCode();
        boolean down = e.getAction() == KeyEvent.ACTION_DOWN;
        int b = buttonFor(key);
        if (b != 0 && (isPad(e.getSource()) || KeyEvent.isGamepadButton(key))) {
            Pad p = padFor(e.getDeviceId());
            if (p != null) { if (down) p.buttons |= b; else p.buttons &= ~b; push(); }
            return true;
        }
        if (key == KeyEvent.KEYCODE_BACK) {     /* the phone's Back gesture pauses the game */
            if (view != null) view.pulse(PAUSE);
            return true;
        }
        return super.dispatchKeyEvent(e);
    }

    private static float axis(MotionEvent e, int a) { float v = e.getAxisValue(a); return Math.abs(v) < 0.15f ? 0 : v; }

    @Override
    public boolean dispatchGenericMotionEvent(MotionEvent e) {
        if ((e.getSource() & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK && e.getAction() == MotionEvent.ACTION_MOVE) {
            Pad p = padFor(e.getDeviceId());
            if (p == null) return true;
            p.lx = axis(e, MotionEvent.AXIS_X); p.ly = axis(e, MotionEvent.AXIS_Y);
            p.rx = axis(e, MotionEvent.AXIS_Z); p.ry = axis(e, MotionEvent.AXIS_RZ);
            float hx = e.getAxisValue(MotionEvent.AXIS_HAT_X), hy = e.getAxisValue(MotionEvent.AXIS_HAT_Y);
            p.hat = (hx < -0.5f ? LEFT : hx > 0.5f ? RIGHT : 0) | (hy < -0.5f ? UP : hy > 0.5f ? DOWN : 0);
            float lt = Math.max(e.getAxisValue(MotionEvent.AXIS_LTRIGGER), e.getAxisValue(MotionEvent.AXIS_BRAKE));
            float rt = Math.max(e.getAxisValue(MotionEvent.AXIS_RTRIGGER), e.getAxisValue(MotionEvent.AXIS_GAS));
            p.trig = (lt > 0.5f ? SWAP : 0) | (rt > 0.5f ? DASH : 0);
            push();
            return true;
        }
        return super.dispatchGenericMotionEvent(e);
    }
}
