package com.draco74.projectdigimon;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.os.SystemClock;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;

/**
 * Multi-touch fighting game overlay mapped directly to ProjectDigimon's InputManager keys:
 *   Move: W/A/S/D | Jump: Space | Attack: F | Special: G | Guard: H | Evolve: Y
 *   Grab: R | L/R: Q/E | Start: Enter
 * In menus the game uses Attack to confirm and Special to go back; BACK is simply Special.
 * The 1P/2P button switches the pad to the game's second keyboard player (arrows + numpad),
 * which is the only way to join and control player 2 in VS PLAYER without a second controller.
 */
public class TouchControlsView extends View {
    public interface KeySink {
        void sendKey(int keyCode, boolean down);
        void openPortMenu();
    }

    private static class Button {
        final String label;
        final int keyCode, keyCode2; // player 1 / player 2 key
        final String hint;           // what it does in menus
        final float rx, ry, rr; // normalized center x, y, radius (fraction of height)
        final int color;
        final boolean isToggle;
        float cx, cy, r;

        Button(String label, String hint, int keyCode, int keyCode2, float rx, float ry, float rr, int color, boolean isToggle) {
            this.label = label;
            this.keyCode = keyCode;
            this.keyCode2 = keyCode2;
            this.hint = hint;
            this.rx = rx;
            this.ry = ry;
            this.rr = rr;
            this.color = color;
            this.isToggle = isToggle;
        }
    }

    private static final int SWITCH_PLAYER = -1, PORT_MENU = -2;
    private static final int REPEAT_DELAY_MS = 380, REPEAT_GAP_MS = 60, REPEAT_HOLD_MS = 90;
    private final KeySink sink;
    private final List<Button> buttons = new ArrayList<>();
    private final Set<Integer> pressedKeys = new HashSet<>();
    private final Map<Integer, List<Integer>> pointerKeys = new HashMap<>();
    private boolean padVisible = true;
    private boolean player2 = false;
    private boolean arrows = false; // menus: arrow keys instead of the stick

    /** Arrow pad for menus, stick for fights. Called on the UI thread. */
    public void setFightMode(boolean fight) {
        if (arrows == !fight) return;
        if (dpadPointerId != -1) pointerKeys.remove(dpadPointerId);
        resetDpad();
        arrows = !fight;
        recomputeAllKeys();
    }

    private void resetDpad() {
        dpadPointerId = -1;
        dpadThumbX = dpadCx;
        dpadThumbY = dpadCy;
        removeCallbacks(repeat);
    }

    /** Menus move one step per press, so a held arrow is released and pressed again. */
    private final Runnable repeat = new Runnable() {
        private boolean released = false;
        @Override public void run() {
            List<Integer> ks = pointerKeys.get(dpadPointerId);
            if (!arrows || dpadPointerId == -1 || ks == null || ks.isEmpty()) { released = false; return; }
            released = !released;
            sink.sendKey(ks.get(0), !released);
            postDelayed(this, released ? REPEAT_GAP_MS : REPEAT_HOLD_MS);
        }
    };

    private void setDpadKeys(int pointer, List<Integer> ks) {
        List<Integer> old = pointerKeys.put(pointer, ks);
        if (arrows && !ks.equals(old)) {
            removeCallbacks(repeat);
            postDelayed(repeat, REPEAT_DELAY_MS);
        }
    }

    private void drawArrow(Canvas c, int dx, int dy, int keyCode) {
        float r = dpadR * 0.40f, x = dpadCx + dx * dpadR * 0.66f, y = dpadCy + dy * dpadR * 0.66f, t = r * 0.5f;
        fillPaint.setColor(pressedKeys.contains(keyCode) ? 0xCCFFFFFF : 0x66546E7A);
        c.drawRoundRect(x - r, y - r, x + r, y + r, r * 0.35f, r * 0.35f, fillPaint);
        c.drawRoundRect(x - r, y - r, x + r, y + r, r * 0.35f, r * 0.35f, strokePaint);
        Path p = new Path();
        p.moveTo(x + dx * t, y + dy * t);
        p.lineTo(x - dx * t + dy * t, y - dy * t + dx * t);
        p.lineTo(x - dx * t - dy * t, y - dy * t - dx * t);
        p.close();
        fillPaint.setColor(pressedKeys.contains(keyCode) ? 0xFF263238 : 0xEEFFFFFF);
        c.drawPath(p, fillPaint);
    }

    // D-pad geometry (normalized)
    private float dpadCx, dpadCy, dpadR;
    private float dpadThumbX, dpadThumbY;
    private int dpadPointerId = -1;

    private final Paint fillPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint strokePaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint textPaint = new Paint(Paint.ANTI_ALIAS_FLAG);

    public TouchControlsView(Context ctx, KeySink sink) {
        super(ctx);
        this.sink = sink;

        strokePaint.setStyle(Paint.Style.STROKE);
        strokePaint.setStrokeWidth(3f);
        textPaint.setColor(Color.WHITE);
        textPaint.setTextAlign(Paint.Align.CENTER);
        textPaint.setFakeBoldText(true);

        // Action buttons (right side)
        buttons.add(new Button("ATK", "OK",   KeyEvent.KEYCODE_F,     KeyEvent.KEYCODE_NUMPAD_1, 0.80f, 0.58f, 0.085f, 0xFFE53935, false));
        buttons.add(new Button("SPC", "BACK", KeyEvent.KEYCODE_G,     KeyEvent.KEYCODE_NUMPAD_2, 0.90f, 0.46f, 0.085f, 0xFF1E88E5, false));
        buttons.add(new Button("JMP", null,   KeyEvent.KEYCODE_SPACE, KeyEvent.KEYCODE_NUMPAD_0, 0.88f, 0.70f, 0.085f, 0xFF43A047, false));
        buttons.add(new Button("GRD", null,   KeyEvent.KEYCODE_H,     KeyEvent.KEYCODE_NUMPAD_3, 0.72f, 0.70f, 0.075f, 0xFFFB8C00, false));
        buttons.add(new Button("GRAB", null,  KeyEvent.KEYCODE_R,     KeyEvent.KEYCODE_NUMPAD_4, 0.71f, 0.48f, 0.060f, 0xFF00ACC1, false));
        buttons.add(new Button("EVO", null,   KeyEvent.KEYCODE_Y,     KeyEvent.KEYCODE_NUMPAD_6, 0.78f, 0.36f, 0.070f, 0xFF8E24AA, false));

        // Top menu/shoulder buttons
        buttons.add(new Button("L",     null, KeyEvent.KEYCODE_Q,     KeyEvent.KEYCODE_NUMPAD_7,     0.06f, 0.12f, 0.055f, 0xFF546E7A, false));
        buttons.add(new Button("R",     null, KeyEvent.KEYCODE_E,     KeyEvent.KEYCODE_NUMPAD_9,     0.94f, 0.12f, 0.055f, 0xFF546E7A, false));
        buttons.add(new Button("BACK",  null, KeyEvent.KEYCODE_G,     KeyEvent.KEYCODE_NUMPAD_2,     0.15f, 0.12f, 0.050f, 0xFF455A64, false));
        buttons.add(new Button("START", null, KeyEvent.KEYCODE_ENTER, KeyEvent.KEYCODE_NUMPAD_ENTER, 0.85f, 0.12f, 0.055f, 0xFF00897B, false));
        buttons.add(new Button("PAD",   null, 0,             0,             0.06f, 0.30f, 0.045f, 0xFF37474F, true));
        buttons.add(new Button("LOG",   null, PORT_MENU,     PORT_MENU,     0.04f, 0.92f, 0.045f, 0xFF37474F, true));
        buttons.add(new Button("1P",    null, SWITCH_PLAYER, SWITCH_PLAYER, 0.94f, 0.30f, 0.045f, 0xFF37474F, true));
    }

    @Override
    protected void onSizeChanged(int w, int h, int oldw, int oldh) {
        super.onSizeChanged(w, h, oldw, oldh);
        dpadCx = w * 0.14f;
        dpadCy = h * 0.58f;
        dpadR  = h * 0.19f;
        dpadThumbX = dpadCx;
        dpadThumbY = dpadCy;
        for (Button b : buttons) {
            b.cx = w * b.rx;
            b.cy = h * b.ry;
            b.r  = h * b.rr;
        }
    }

    @Override
    protected void onDraw(Canvas c) {
        strokePaint.setColor(0x88FFFFFF);
        if (padVisible && arrows) {
            drawArrow(c, -1, 0, player2 ? KeyEvent.KEYCODE_DPAD_LEFT : KeyEvent.KEYCODE_A);
            drawArrow(c, 1, 0, player2 ? KeyEvent.KEYCODE_DPAD_RIGHT : KeyEvent.KEYCODE_D);
            drawArrow(c, 0, -1, player2 ? KeyEvent.KEYCODE_DPAD_UP : KeyEvent.KEYCODE_W);
            drawArrow(c, 0, 1, player2 ? KeyEvent.KEYCODE_DPAD_DOWN : KeyEvent.KEYCODE_S);
        } else if (padVisible) {
            fillPaint.setColor(0x44000000);
            c.drawCircle(dpadCx, dpadCy, dpadR, fillPaint);
            c.drawCircle(dpadCx, dpadCy, dpadR, strokePaint);
            fillPaint.setColor(dpadPointerId != -1 ? 0xAAFFFFFF : 0x66FFFFFF);
            c.drawCircle(dpadThumbX, dpadThumbY, dpadR * 0.42f, fillPaint);
        }

        for (Button b : buttons) {
            if (!padVisible && b.keyCode != 0) continue;
            boolean p2Switch = b.keyCode == SWITCH_PLAYER;
            boolean active = p2Switch ? player2 : !b.isToggle && pressedKeys.contains(key(b));
            int alpha = active ? 0xCC : 0x66;
            fillPaint.setColor((alpha << 24) | (b.color & 0x00FFFFFF));
            strokePaint.setColor(active ? 0xFFFFFFFF : 0x99FFFFFF);
            c.drawCircle(b.cx, b.cy, b.r, fillPaint);
            c.drawCircle(b.cx, b.cy, b.r, strokePaint);

            textPaint.setTextSize(b.r * 0.58f);
            float ty = b.cy - (textPaint.descent() + textPaint.ascent()) * 0.5f;
            c.drawText(p2Switch && player2 ? "2P" : b.label, b.cx, ty, textPaint);
            if (b.hint != null) {
                textPaint.setTextSize(b.r * 0.30f);
                c.drawText(b.hint, b.cx, b.cy + b.r * 0.62f, textPaint);
            }
        }
    }

    private int key(Button b) { return player2 ? b.keyCode2 : b.keyCode; }

    private void releaseAll() {
        pointerKeys.clear();
        resetDpad();
        recomputeAllKeys();
    }

    private void updateKeys(Set<Integer> nextKeys) {
        for (Integer k : new HashSet<>(pressedKeys)) {
            if (!nextKeys.contains(k)) {
                pressedKeys.remove(k);
                sink.sendKey(k, false);
            }
        }
        for (Integer k : nextKeys) {
            if (!pressedKeys.contains(k)) {
                pressedKeys.add(k);
                sink.sendKey(k, true);
            }
        }
    }

    private void recomputeAllKeys() {
        Set<Integer> next = new HashSet<>();
        for (List<Integer> ks : pointerKeys.values()) {
            next.addAll(ks);
        }
        updateKeys(next);
        invalidate();
    }

    private List<Integer> computeDpadKeys(float x, float y) {
        float dx = x - dpadCx;
        float dy = y - dpadCy;
        float dist = (float) Math.hypot(dx, dy);
        if (dist > dpadR) {
            dpadThumbX = dpadCx + dx * (dpadR / dist);
            dpadThumbY = dpadCy + dy * (dpadR / dist);
        } else {
            dpadThumbX = x;
            dpadThumbY = y;
        }
        List<Integer> ks = new ArrayList<>();
        float dead = dpadR * 0.22f;
        if (arrows) { // one direction at a time: the nearer axis wins
            if (Math.abs(dx) > Math.abs(dy)) dy = 0; else dx = 0;
        }
        if (dx < -dead) ks.add(player2 ? KeyEvent.KEYCODE_DPAD_LEFT : KeyEvent.KEYCODE_A);
        if (dx >  dead) ks.add(player2 ? KeyEvent.KEYCODE_DPAD_RIGHT : KeyEvent.KEYCODE_D);
        if (dy < -dead) ks.add(player2 ? KeyEvent.KEYCODE_DPAD_UP : KeyEvent.KEYCODE_W);
        if (dy >  dead) ks.add(player2 ? KeyEvent.KEYCODE_DPAD_DOWN : KeyEvent.KEYCODE_S);
        return ks;
    }

    @Override
    public boolean onTouchEvent(MotionEvent ev) {
        int action = ev.getActionMasked();
        int idx = ev.getActionIndex();
        int pid = ev.getPointerId(idx);

        if (action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_POINTER_DOWN) {
            float x = ev.getX(idx);
            float y = ev.getY(idx);

            // Check toggle button first
            for (Button b : buttons) {
                if (b.keyCode == SWITCH_PLAYER && padVisible && Math.hypot(x - b.cx, y - b.cy) <= b.r * 1.25f) {
                    releaseAll(); // lift the old player's keys before the mapping changes
                    player2 = !player2;
                    invalidate();
                    return true;
                }
                if (b.keyCode == PORT_MENU && padVisible && Math.hypot(x - b.cx, y - b.cy) <= b.r * 1.25f) {
                    releaseAll();
                    sink.openPortMenu();
                    return true;
                }
                if (b.keyCode == 0 && Math.hypot(x - b.cx, y - b.cy) <= b.r * 1.25f) {
                    padVisible = !padVisible;
                    if (!padVisible) {
                        releaseAll();
                    } else {
                        invalidate();
                    }
                    return true;
                }
            }
            if (!padVisible) return false;

            // Check D-pad
            if (dpadPointerId == -1 && Math.hypot(x - dpadCx, y - dpadCy) <= dpadR * 1.35f) {
                dpadPointerId = pid;
                setDpadKeys(pid, computeDpadKeys(x, y));
                recomputeAllKeys();
                return true;
            }
            // Check buttons
            for (Button b : buttons) {
                if (b.isToggle) continue;
                if (Math.hypot(x - b.cx, y - b.cy) <= b.r * 1.2f) {
                    List<Integer> ks = new ArrayList<>();
                    ks.add(key(b));
                    pointerKeys.put(pid, ks);
                    recomputeAllKeys();
                    return true;
                }
            }
            return false; // let taps outside controls reach Unity UI!
        }

        if (action == MotionEvent.ACTION_MOVE) {
            boolean handled = false;
            for (int i = 0; i < ev.getPointerCount(); i++) {
                int p = ev.getPointerId(i);
                if (p == dpadPointerId) {
                    setDpadKeys(p, computeDpadKeys(ev.getX(i), ev.getY(i)));
                    handled = true;
                }
            }
            if (handled) recomputeAllKeys();
            return handled;
        }

        if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_POINTER_UP || action == MotionEvent.ACTION_CANCEL) {
            if (action == MotionEvent.ACTION_CANCEL) {
                releaseAll();
                return true;
            }
            boolean had = pointerKeys.remove(pid) != null;
            if (pid == dpadPointerId) {
                resetDpad();
                had = true;
            }
            if (had) recomputeAllKeys();
            return had;
        }

        return false;
    }
}
