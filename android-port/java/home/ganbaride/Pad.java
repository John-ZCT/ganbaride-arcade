package home.ganbaride;

import android.graphics.*;
import android.view.*;
import static home.ganbaride.GameActivity.*;

/** The gamepad on the screen: half transparent outlines, in the colours the arcade buttons have in the game. Also turns touches on the lower DS screen into touches of the game. */
class Pad extends View {
    static final int MENU = 1 << 30, CROSS = UP | DOWN | LEFT | RIGHT;
    static class Key { int bit, color; String label; float x, y, w, h; boolean round; }      // x, y: the middle; w, h: half the size
    final GameActivity act; final Key[] all = {key(GameActivity.Y, 0xff4cff6a, "Y", true), key(A, 0xff5ab4ff, "A", true), key(GameActivity.X, 0xffff5a5a, "X", true), key(B, 0xffd58cff, "B", true), key(SHOULDER_L, -1, "L", false), key(SHOULDER_R, -1, "R", false), key(SELECT, -1, "SELECT", false), key(START, -1, "START", false), key(MENU, -1, "≡", false), key(SPEED, -1, "1×", false)};
    final float dp = getResources().getDisplayMetrics().density; final float[] rects = new float[8]; final Paint line = new Paint(Paint.ANTI_ALIAS_FLAG), text = new Paint(Paint.ANTI_ALIAS_FLAG); final Path cross = new Path(), arm = new Path();
    final int[] held = new int[32]; float cx, cy, r; int keys, touch, last, left, top, right, bottom; boolean hidden;      // held: what each finger is on; -1 = the lower screen. cx, cy: middle of the direction cross; r: half a button
    static Key key(int bit, int color, String label, boolean round) { Key k = new Key(); k.bit = bit; k.color = color; k.label = label; k.round = round; return k; }

    Pad(GameActivity a) { super(a); act = a; line.setStyle(Paint.Style.STROKE); text.setTextAlign(Paint.Align.CENTER); text.setTypeface(Typeface.DEFAULT_BOLD); }
    void hide(boolean on) { if (hidden != on) { hidden = on; release(); } invalidate(); }
    void release() { java.util.Arrays.fill(held, 0); keys = touch = 0; act.send(); invalidate(); }
    boolean visible() { return act.running && !hidden && act.prefs.getBoolean("pad", true); }

    @Override public WindowInsets onApplyWindowInsets(WindowInsets i) {
        DisplayCutout c = Build_28 ? i.getDisplayCutout() : null; left = c == null ? 0 : c.getSafeInsetLeft(); top = c == null ? 0 : c.getSafeInsetTop(); right = c == null ? 0 : c.getSafeInsetRight(); bottom = c == null ? 0 : c.getSafeInsetBottom(); place(getWidth(), getHeight()); return i;
    }
    static final boolean Build_28 = android.os.Build.VERSION.SDK_INT >= 28;
    @Override protected void onSizeChanged(int w, int h, int ow, int oh) { place(w, h); }
    void set(int i, float x, float y, float w, float h) { Key k = all[i]; k.x = x; k.y = y; k.w = w; k.h = h; }
    void place(int w, int h) {                           // upright: the screens one above the other and the gamepad below them, as far as there is room. On its side: next to each other, the gamepad over them
        if (w == 0 || h == 0) return;
        final boolean tall = h > w; final float s = tall ? Math.min(w / 256f, (h - top - bottom) / 384f) : Math.min((w - left - right) / 512f, h / 192f), x0 = tall ? (w - 256 * s) / 2 : left + (w - left - right - 512 * s) / 2, y0 = tall ? top : (h - 192 * s) / 2;
        for (int i = 0; i < 2; i++) { rects[i * 4] = x0 + (tall ? 0 : i * 256 * s); rects[i * 4 + 1] = y0 + (tall ? i * 192 * s : 0); rects[i * 4 + 2] = 256 * s; rects[i * 4 + 3] = 192 * s; }
        act.screens(rects);
        r = Math.min(30 * dp, Math.min(w, h) * .077f); final float d = r * 1.62f, edge = r * 2.62f + 12 * dp, end = tall ? y0 + 384 * s : 0, pill = r * .55f; float x = w - right - edge, y;
        if (tall) y = Math.min(h - bottom - edge - 6 * dp, Math.max(end + pill * 2 + 14 * dp + r * 2.62f, (end + pill * 2 + h - bottom) / 2)); else y = h - bottom - edge - 4 * dp;
        cx = left + edge; cy = y; set(0, x - d, y, r, r); set(1, x + d, y, r, r); set(2, x, y - d, r, r); set(3, x, y + d, r, r);
        final float row = tall ? y - r * 2.62f - pill - 6 * dp : Math.max(pill + 10 * dp, y - r * 2.62f - pill * 3), low = tall ? row : h - bottom - pill - 10 * dp, mid = w / 2f;
        set(4, left + 12 * dp + r * 1.1f, row, r * 1.1f, pill); set(5, w - right - 12 * dp - r * 1.1f, row, r * 1.1f, pill); set(6, mid - r * 1.85f, low, r * 1.15f, pill); set(7, mid + r * 1.85f, low, r * 1.15f, pill); set(8, tall ? mid : mid - pill * 1.4f, tall ? low : pill + 10 * dp, pill, pill); set(9, tall ? mid : mid + pill * 1.4f, tall ? low + pill * 2 + 10 * dp : pill + 10 * dp, pill, pill);
        final float a = r * .85f, b = r * 2.5f, q = r * .28f; cross.reset(); Path v = new Path(); v.addRoundRect(cx - a, cy - b, cx + a, cy + b, q, q, Path.Direction.CW); cross.addRoundRect(cx - b, cy - a, cx + b, cy + a, q, q, Path.Direction.CW); cross.op(v, Path.Op.UNION); invalidate();
    }

    void outline(Canvas c, Path p, Key k, int color, boolean on) {        // a dark line under the coloured one keeps it visible on any picture
        for (int i = 0; i < 2; i++) {
            line.setColor(i == 0 ? 0x90000000 : (on ? 0xf0000000 : 0xa0000000) | color & 0xffffff); line.setStrokeWidth((i == 0 ? 4.5f : on ? 3 : 2) * dp);
            if (p != null) c.drawPath(p, line); else if (k.round) c.drawCircle(k.x, k.y, k.w, line); else c.drawRoundRect(k.x - k.w, k.y - k.h, k.x + k.w, k.y + k.h, k.h, k.h, line);
        }
    }
    @Override protected void onDraw(Canvas c) {
        if (!visible()) return;
        outline(c, cross, null, -1, (keys & CROSS) != 0);
        for (int i = 0; i < 4; i++) {                    // the four arrows
            final boolean on = (keys & new int[]{UP, RIGHT, DOWN, LEFT}[i]) != 0; c.save(); c.rotate(i * 90, cx, cy); arm.reset(); arm.moveTo(cx - r * .36f, cy - r * 1.55f); arm.lineTo(cx, cy - r * 2.05f); arm.lineTo(cx + r * .36f, cy - r * 1.55f); outline(c, arm, null, -1, on); c.restore();
        }
        for (Key k : all) {
            if (k.bit == SPEED && act.online) continue;
            final boolean on = (keys & k.bit) != 0 || k.bit == SPEED && act.fast > 0; if (k.bit == SPEED) k.label = (1 << act.fast) + "×";
            outline(c, null, k, k.color, on); text.setTextSize(k.round ? k.h * .8f : k.label.length() > 2 ? k.h * .8f : k.h * 1.15f); text.setColor((on ? 0xf0000000 : 0xa0000000) | k.color & 0xffffff); text.setShadowLayer(2.5f * dp, 0, 0, 0xc0000000); c.drawText(k.label, k.x, k.y - (text.ascent() + text.descent()) / 2, text);
        }
    }

    int at(float x, float y, int was) {                  // which buttons a finger at this place presses
        final float dx = x - cx, dy = y - cy, far = dx * dx + dy * dy;
        if (was == 0 ? far < 9 * r * r : (was & CROSS) != 0) {
            if (far < r * r * .16f) return was != 0 ? was : 0;
            final double w = Math.toDegrees(Math.atan2(dy, dx)); final int e = (int) Math.floor((w + 382.5) / 45) % 8; return new int[]{RIGHT, RIGHT | DOWN, DOWN, DOWN | LEFT, LEFT, LEFT | UP, UP, UP | RIGHT}[e];
        }
        Key best = null; float near = 1; for (Key k : all) { final float m = k.round ? k.w * .3f : 8 * dp, ex = (x - k.x) / (k.w + m), ey = (y - k.y) / (k.h + m), z = k.round ? ex * ex + ey * ey : Math.max(ex * ex, ey * ey); if (z < near) { near = z; best = k; } } return best == null ? 0 : best.bit;
    }
    @Override public boolean onTouchEvent(MotionEvent e) {
        if (!act.running) return false;
        final int n = e.getActionMasked(), up = n == MotionEvent.ACTION_UP || n == MotionEvent.ACTION_POINTER_UP ? e.getActionIndex() : -1; final boolean down = n == MotionEvent.ACTION_DOWN || n == MotionEvent.ACTION_POINTER_DOWN; if (n == MotionEvent.ACTION_DOWN) { java.util.Arrays.fill(held, 0); if (hidden) hide(false); }
        for (int i = 0; i < e.getPointerCount(); i++) {
            final int id = e.getPointerId(i) & 31; final float x = e.getX(i), y = e.getY(i); if (i == up || n == MotionEvent.ACTION_CANCEL) { held[id] = 0; continue; }
            final boolean begins = down && i == e.getActionIndex(); if (begins) held[id] = visible() ? at(x, y, 0) : 0; else if (held[id] != -1 && held[id] != MENU) { final int v = at(x, y, held[id]); held[id] = v == MENU ? 0 : v; }
            final float u = (x - rects[4]) * 256 / rects[6], v = (y - rects[5]) * 192 / rects[7];
            if (begins && held[id] == 0 && u >= 0 && v >= 0 && u < 256 && v < 192) held[id] = -1;
            if (held[id] == -1) touch = 1 << 12 | (int) Math.max(0, Math.min(255, u)) << 13 | (int) Math.max(0, Math.min(191, v)) << 21;
        }
        int k = 0; boolean pen = false; for (int h : held) if (h == -1) pen = true; else k |= h; if (!pen) touch = 0;
        if ((k & ~last) != 0 && act.prefs.getBoolean("buzz", true)) performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY, HapticFeedbackConstants.FLAG_IGNORE_GLOBAL_SETTING);
        if ((k & MENU) != 0 && (last & MENU) == 0) { release(); last = 0; act.menu(); return true; }
        keys = k & ~MENU; if (k != last) invalidate(); last = k; act.send(); return true;
    }
}
