package org.recomp.aa;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.RectF;
import android.view.MotionEvent;
import android.view.View;

/**
 * Touch controls drawn over the game surface. All input goes to the game as X11 events through
 * AAActivity.nativeInput(type, a, b) (src/aa_x11.c aa_inject): 0 = key (X keysym, down), 1 = mouse button (X button,
 * down), 2 = relative pointer motion, 3 = absolute pointer (view pixels), 4 = view size.
 * The game's own grab state decides the mode (gl_glx.c: XGrabPointer in game, XUngrabPointer in menus):
 *  - menus: one finger = absolute pointer, down/up = left button (click, drag sliders)
 *  - in game: left half = movement stick (W/A/S/D held), right half = look (relative motion), buttons on the right.
 */
public class TouchLayer extends View {
    static final int XK_ESC = 0xff1b, XK_TAB = 0xff09, XK_SPACE = 0x20, XK_W = 0x77, XK_A = 0x61, XK_S = 0x73, XK_D = 0x64,
                     XK_C = 0x63, XK_GRAVE = 0x60;
    final AAActivity act;
    final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG), line = new Paint(Paint.ANTI_ALIAS_FLAG), text = new Paint(Paint.ANTI_ALIAS_FLAG);

    static class Btn {
        String label; float x, y, r; boolean rect; RectF box; int kind, code; int pid = -1; boolean topBar;
        Btn(String l, int kind, int code) { label = l; this.kind = kind; this.code = code; }
        boolean hit(float px, float py) {
            if (rect) return box.contains(px, py);
            float dx = px - x, dy = py - y; return dx * dx + dy * dy <= r * r * 1.15f;
        }
    }
    // kind: 0 = key (held), 1 = mouse button (held), 2 = mouse button click (press+release), 3 = keyboard toggle
    final Btn fire = new Btn("FIRE", 1, 1), alt = new Btn("ALT", 1, 3), jump = new Btn("JUMP", 0, XK_SPACE),
              duck = new Btn("DUCK", 0, XK_C), wpn = new Btn("WPN", 2, 4),
              esc = new Btn("ESC", 0, XK_ESC), score = new Btn("SCORE", 0, XK_TAB), kbd = new Btn("KBD", 3, 0),
              con = new Btn("CON", 0, XK_GRAVE);
    // menus get their own copies on the right edge: the in-game top bar covered the first rows of the option pages
    final Btn mesc = new Btn("ESC", 0, XK_ESC), mkbd = new Btn("KBD", 3, 0), mcon = new Btn("CON", 0, XK_GRAVE);
    final Btn[] game = {fire, alt, jump, duck, wpn, esc, score, kbd, con};
    final Btn[] menu = {mesc, mkbd, mcon};
    final Btn[] all = {fire, alt, jump, duck, wpn, esc, score, kbd, con, mesc, mkbd, mcon};

    int stickId = -1, lookId = -1, menuId = -1;
    float stickX, stickY, stickCX, stickCY, lookX, lookY;
    boolean kw, ka, ks, kd;
    boolean grabbed;
    float lookSens;   // look pixels -> X pointer pixels (launcher "Look speed", default 2x)

    public TouchLayer(AAActivity a) {
        super(a);
        act = a;
        lookSens = a.lookSpeed();
        text.setColor(0xe0ffffff); text.setTextAlign(Paint.Align.CENTER); text.setFakeBoldText(true);
        line.setStyle(Paint.Style.STROKE); line.setStrokeWidth(3f); line.setColor(0x90ffffff);
        fill.setStyle(Paint.Style.FILL);
        setFocusable(false);
        tick();
    }

    void tick() {   // follow the game's grab state (menu <-> game) and keep the overlay drawn accordingly
        boolean g = false;
        try { g = AAActivity.nativeGrabbed() != 0; } catch (Throwable ignored) { }
        if (g != grabbed) { releaseAll(); grabbed = g; invalidate(); }
        postDelayed(this::tick, 250);
    }

    @Override
    protected void onSizeChanged(int w, int h, int ow, int oh) {
        try { AAActivity.nativeInput(4, w, h); } catch (Throwable ignored) { }
        float R = h * 0.085f;
        place(fire, w - 1.7f * R, h - 1.9f * R, 1.35f * R);
        place(alt, w - 4.3f * R, h - 1.2f * R, 0.95f * R);
        place(jump, w - 1.6f * R, h - 4.7f * R, 0.95f * R);
        place(duck, w - 4.3f * R, h - 3.6f * R, 0.95f * R);
        place(wpn, w - 1.5f * R, h * 0.30f, 0.8f * R);
        float bw = h * 0.16f, bh = h * 0.075f, y0 = h * 0.015f;
        Btn[] top = {esc, score, con, kbd};
        for (int i = 0; i < top.length; i++) {
            top[i].rect = true; top[i].topBar = true;
            float x0 = w * 0.30f + i * (bw + h * 0.02f);
            top[i].box = new RectF(x0, y0, x0 + bw, y0 + bh);
            top[i].x = top[i].box.centerX(); top[i].y = top[i].box.centerY();
        }
        Btn[] side = {mesc, mkbd, mcon};
        float mw = h * 0.13f, mh = h * 0.085f;
        for (int i = 0; i < side.length; i++) {
            side[i].rect = true;
            float x0 = w - mw - h * 0.015f, y1 = h * 0.50f + i * (mh + h * 0.02f);
            side[i].box = new RectF(x0, y1, x0 + mw, y1 + mh);
            side[i].x = side[i].box.centerX(); side[i].y = side[i].box.centerY();
        }
        text.setTextSize(h * 0.032f);
    }
    static void place(Btn b, float x, float y, float r) { b.x = x; b.y = y; b.r = r; }

    void key(int ks, boolean down) { AAActivity.nativeInput(0, ks, down ? 1 : 0); }
    void press(Btn b, boolean down) {
        switch (b.kind) {
            case 0: key(b.code, down); break;
            case 1: AAActivity.nativeInput(1, b.code, down ? 1 : 0); break;
            case 2: if (down) { AAActivity.nativeInput(1, b.code, 1); AAActivity.nativeInput(1, b.code, 0); } break;
            case 3: if (down) act.toggleKeyboard(); break;
        }
    }
    void setMove(boolean w, boolean a, boolean s, boolean d) {
        if (w != kw) key(XK_W, kw = w);
        if (a != ka) key(XK_A, ka = a);
        if (s != ks) key(XK_S, ks = s);
        if (d != kd) key(XK_D, kd = d);
    }
    void releaseAll() {
        for (Btn b : all) if (b.pid >= 0) { press(b, false); b.pid = -1; }
        setMove(false, false, false, false);
        if (menuId >= 0) AAActivity.nativeInput(1, 1, 0);
        stickId = lookId = menuId = -1;
    }

    Btn hitButton(float x, float y) {
        for (Btn b : grabbed ? game : menu) if (b.hit(x, y)) return b;
        return null;
    }

    @Override
    public boolean onTouchEvent(MotionEvent e) {
        int act_ = e.getActionMasked(), idx = e.getActionIndex();
        switch (act_) {
            case MotionEvent.ACTION_DOWN: case MotionEvent.ACTION_POINTER_DOWN: {
                try { boolean g = AAActivity.nativeGrabbed() != 0; if (g != grabbed) { releaseAll(); grabbed = g; } } catch (Throwable ignored) { }
                int id = e.getPointerId(idx); float x = e.getX(idx), y = e.getY(idx);
                Btn b = hitButton(x, y);
                if (b != null) { b.pid = id; press(b, true); invalidate(); break; }
                if (!grabbed) {
                    if (menuId < 0) { menuId = id; AAActivity.nativeInput(3, (int) x, (int) y); AAActivity.nativeInput(1, 1, 1); }
                } else if (x < getWidth() * 0.5f) {
                    if (stickId < 0) { stickId = id; stickCX = stickX = x; stickCY = stickY = y; }
                } else if (lookId < 0) { lookId = id; lookX = x; lookY = y; }
                invalidate();
                break;
            }
            case MotionEvent.ACTION_MOVE: {
                for (int i = 0; i < e.getPointerCount(); i++) {
                    int id = e.getPointerId(i); float x = e.getX(i), y = e.getY(i);
                    if (id == menuId) AAActivity.nativeInput(3, (int) x, (int) y);
                    else if (id == stickId) {
                        stickX = x; stickY = y;
                        float dx = x - stickCX, dy = y - stickCY, dz = getHeight() * 0.035f;
                        setMove(dy < -dz, dx < -dz, dy > dz, dx > dz);
                    } else if (id == lookId) {
                        int dx = Math.round((x - lookX) * lookSens), dy = Math.round((y - lookY) * lookSens);
                        if (dx != 0 || dy != 0) { AAActivity.nativeInput(2, dx, dy); lookX += dx / lookSens; lookY += dy / lookSens; }
                    }
                }
                invalidate();
                break;
            }
            case MotionEvent.ACTION_UP: case MotionEvent.ACTION_POINTER_UP: case MotionEvent.ACTION_CANCEL: {
                int id = e.getPointerId(idx);
                if (act_ == MotionEvent.ACTION_CANCEL) { releaseAll(); invalidate(); break; }
                for (Btn b : all) if (b.pid == id) { press(b, false); b.pid = -1; }
                if (id == menuId) { AAActivity.nativeInput(1, 1, 0); menuId = -1; }
                if (id == stickId) { stickId = -1; setMove(false, false, false, false); }
                if (id == lookId) lookId = -1;
                invalidate();
                break;
            }
        }
        return true;
    }

    @Override
    protected void onDraw(Canvas c) {
        for (Btn b : grabbed ? game : menu) {
            fill.setColor(b.pid >= 0 ? 0x70ffffff : 0x30000000);
            if (b.rect) { c.drawRoundRect(b.box, 12, 12, fill); c.drawRoundRect(b.box, 12, 12, line); }
            else { c.drawCircle(b.x, b.y, b.r, fill); c.drawCircle(b.x, b.y, b.r, line); }
            c.drawText(b.label, b.x, b.y + text.getTextSize() * 0.35f, text);
        }
        if (grabbed && stickId >= 0) {
            float R = getHeight() * 0.12f;
            fill.setColor(0x30ffffff); c.drawCircle(stickCX, stickCY, R, fill); c.drawCircle(stickCX, stickCY, R, line);
            fill.setColor(0x80ffffff); c.drawCircle(stickX, stickY, R * 0.35f, fill);
        }
    }
}
