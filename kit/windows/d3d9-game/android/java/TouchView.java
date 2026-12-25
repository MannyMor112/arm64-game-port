package org.recomp.tmnt2;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.view.MotionEvent;
import android.view.View;

/* On-screen controls: a stick that appears where the left thumb lands, and buttons on the right. They sit mostly
 * in the bars beside the 4:3 picture. Hidden once a controller is used; a tap brings them back. */
class TouchView extends View {
    private static final class Btn {
        final int bit; final String label; final int color; float x, y, r;
        Btn(int bit, String label, int color) { this.bit = bit; this.label = label; this.color = color; }
    }
    private final GameActivity owner;
    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG), edge = new Paint(Paint.ANTI_ALIAS_FLAG), text = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Btn weak = new Btn(GameActivity.WEAK, "WEAK", 0xff3f9e3f), strong = new Btn(GameActivity.STRONG, "STRONG", 0xffc8502f),
        jump = new Btn(GameActivity.JUMP, "JUMP", 0xff3f78c8), star = new Btn(GameActivity.STAR, "STAR", 0xffb09030),
        dash = new Btn(GameActivity.DASH, "DASH", 0xff607080), guard = new Btn(GameActivity.GUARD, "GUARD", 0xff607080),
        swap = new Btn(GameActivity.SWAP, "SWAP", 0xff8060a0), start = new Btn(GameActivity.START, "START", 0xff505050),
        pause = new Btn(GameActivity.PAUSE, "PAUSE", 0xff505050), camera = new Btn(GameActivity.CAMERA, "CAM", 0xff505050);
    private final Btn[] all = { weak, strong, jump, star, dash, guard, swap, start, pause, camera };
    private final Btn[] held = new Btn[16];     /* by pointer id */
    private int stickId = -1, pulse;
    private float ox, oy, sx, sy, reach, homeX, homeY;
    private boolean hidden;

    TouchView(GameActivity owner) {
        super(owner);
        this.owner = owner;
        edge.setStyle(Paint.Style.STROKE);
        text.setColor(0xffffffff); text.setTextAlign(Paint.Align.CENTER);
        text.setTypeface(android.graphics.Typeface.DEFAULT_BOLD);
        setSoundEffectsEnabled(false);
    }

    void setHidden(boolean h) { hidden = h; reset(); }
    void reset() {
        java.util.Arrays.fill(held, null); stickId = -1; sx = sy = 0; pulse = 0;
        invalidate();
    }
    /* press a button for a moment, long enough for the game to see it */
    void pulse(int bit) {
        pulse |= bit; send();
        postDelayed(() -> { pulse &= ~bit; send(); }, 120);
    }

    private static void put(Btn b, float x, float y, float r) { b.x = x; b.y = y; b.r = r; }

    @Override
    protected void onSizeChanged(int w, int h, int ow, int oh) {
        float u = h / 1080f;
        reach = 130 * u; homeX = 235 * u; homeY = h - 330 * u;
        float cx = w - 245 * u, cy = h - 300 * u, d = 128 * u, r = 82 * u;
        put(weak, cx - d, cy, r); put(strong, cx, cy - d, r); put(jump, cx, cy + d, r); put(star, cx + d, cy, r);
        put(dash, cx - d * 1.05f, cy - d * 2.15f, 66 * u); put(guard, cx + d * 0.1f, cy - d * 2.45f, 66 * u);
        put(swap, cx + d * 1.2f, cy - d * 2.05f, 66 * u);
        put(start, w - 110 * u, 85 * u, 58 * u); put(pause, w - 260 * u, 85 * u, 58 * u); put(camera, 110 * u, 85 * u, 58 * u);
        text.setTextSize(30 * u); edge.setStrokeWidth(3 * u);
    }

    private void send() {
        int b = pulse;
        for (Btn x : held) if (x != null) b |= x.bit;
        owner.touchState(b, sx, sy);
        invalidate();
    }

    private Btn hit(float x, float y) {
        Btn best = null; float bd = 1.25f;      /* a little larger than drawn */
        for (Btn b : all) {
            float dist = (float) Math.hypot(x - b.x, y - b.y) / b.r;
            if (dist < bd) { bd = dist; best = b; }
        }
        return best;
    }

    private void stick(float x, float y) {
        float dx = (x - ox) / reach, dy = (y - oy) / reach, len = (float) Math.hypot(dx, dy);
        if (len > 1) { dx /= len; dy /= len; }
        if (len < 0.18f) dx = dy = 0;
        sx = dx; sy = dy;
    }

    @Override
    public boolean onTouchEvent(MotionEvent e) {
        int i = e.getActionIndex(), id = e.getPointerId(i);
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN: case MotionEvent.ACTION_POINTER_DOWN: {
                if (hidden) { hidden = false; invalidate(); return true; }
                Btn b = hit(e.getX(i), e.getY(i));
                if (b != null) { if (id < held.length) held[id] = b; }
                else if (stickId < 0 && e.getX(i) < getWidth() * 0.45f) { stickId = id; ox = e.getX(i); oy = e.getY(i); sx = sy = 0; }
                break;
            }
            case MotionEvent.ACTION_MOVE:
                for (int k = 0; k < e.getPointerCount(); k++) {
                    int p = e.getPointerId(k);
                    if (p == stickId) stick(e.getX(k), e.getY(k));
                    else if (p < held.length && held[p] != null) {      /* sliding from one button to another */
                        Btn b = hit(e.getX(k), e.getY(k));
                        if (b != null) held[p] = b;
                    }
                }
                break;
            case MotionEvent.ACTION_UP: case MotionEvent.ACTION_POINTER_UP:
                if (id == stickId) { stickId = -1; sx = sy = 0; }
                else if (id < held.length && held[id] != null) {
                    int bit = held[id].bit; held[id] = null;
                    if (e.getEventTime() - e.getDownTime() < 80) { pulse(bit); return true; }   /* very short taps */
                }
                break;
            case MotionEvent.ACTION_CANCEL: reset(); break;
        }
        send();
        return true;
    }

    private void circle(Canvas c, float x, float y, float r, int color, int alpha) {
        fill.setColor(color); fill.setAlpha(alpha); c.drawCircle(x, y, r, fill);
        edge.setColor(0xffffffff); edge.setAlpha(Math.min(255, alpha + 40)); c.drawCircle(x, y, r, edge);
    }

    @Override
    protected void onDraw(Canvas c) {
        if (hidden) return;
        float bx = stickId >= 0 ? ox : homeX, by = stickId >= 0 ? oy : homeY;
        circle(c, bx, by, reach, 0xff303030, 70);
        circle(c, bx + sx * reach, by + sy * reach, reach * 0.5f, 0xffd0d0d0, 110);
        for (Btn b : all) {
            boolean on = false;
            for (Btn x : held) on |= x == b;
            circle(c, b.x, b.y, b.r, b.color, on ? 220 : 110);
            float s = text.getTextSize();
            if (text.measureText(b.label) > b.r * 1.7f) text.setTextSize(s * b.r * 1.7f / text.measureText(b.label));
            c.drawText(b.label, b.x, b.y - (text.ascent() + text.descent()) / 2, text);
            text.setTextSize(s);
        }
    }
}
