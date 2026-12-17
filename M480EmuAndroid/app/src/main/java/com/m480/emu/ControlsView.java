package com.m480.emu;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Rect;
import android.graphics.RectF;
import android.view.HapticFeedbackConstants;
import android.view.MotionEvent;
import android.view.View;

/**
 * Lays out the game picture and draws the on-screen buttons over the whole screen.
 * Portrait: picture on top, buttons below.  Landscape: picture in the middle,
 * translucent buttons on both sides.
 */
final class ControlsView extends View {
    interface Listener {
        void onGameRect(Rect r);
        void onMenu();
        void onFastForward();
        void onInput(int mask);
    }

    private static final int K_DPAD = 0, K_A = 1, K_B = 2, K_L = 3, K_R = 4, K_START = 5, K_SELECT = 6,
            K_MENU = 7, K_FF = 8, N = 9;
    private static final String[] LABEL = {"", "A", "B", "L", "R", "START", "SELECT", "메뉴", "▶▶"};
    private static final int[] BIT = {0, NativeCore.A, NativeCore.B, NativeCore.L, NativeCore.R,
            NativeCore.START, NativeCore.SELECT, 0, 0};

    private final RectF[] box = new RectF[N];   // pills; circles use the box's centre + half width
    private final boolean[] round = {true, true, true, false, false, false, false, false, false};
    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG), line = new Paint(Paint.ANTI_ALIAS_FLAG),
            text = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Rect game = new Rect();
    private final float dp;
    private Listener listener;
    private int mask;
    private boolean ffOn;
    private boolean hiddenByPad;
    private int opacity = 100;   // percent of the default look

    ControlsView(Context c) {
        super(c);
        dp = c.getResources().getDisplayMetrics().density;
        for (int i = 0; i < N; i++) box[i] = new RectF();
        line.setStyle(Paint.Style.STROKE);
        line.setStrokeWidth(2 * dp);
        text.setTextAlign(Paint.Align.CENTER);
        text.setFakeBoldText(true);
        setHapticFeedbackEnabled(true);
    }

    void setListener(Listener l) { listener = l; }

    void setFastForward(boolean on) { ffOn = on; invalidate(); }

    void setOpacity(int pct) { opacity = pct; invalidate(); }

    /** A gamepad is in use: hide the touch buttons until the screen is touched again. */
    void hideForPad() {
        if (!hiddenByPad) { hiddenByPad = true; invalidate(); }
    }

    Rect gameRect() { return game; }

    @Override
    protected void onSizeChanged(int w, int h, int ow, int oh) {
        layoutAll(w, h);
        if (listener != null) listener.onGameRect(new Rect(game));
    }

    private void circle(int k, float cx, float cy, float r) { box[k].set(cx - r, cy - r, cx + r, cy + r); }

    private void pill(int k, float cx, float cy, float w, float h) { box[k].set(cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2); }

    private void layoutAll(int w, int h) {
        if (h >= w) {   // portrait
            int gh = w * 2 / 3;
            game.set(0, 0, w, gh);
            float top = gh, area = h - gh;
            float s = Math.max(0.7f, Math.min(1.5f, Math.min(w / (360 * dp), area / (330 * dp))));
            float mid = top + area * 0.52f;
            pill(K_L, 12 * dp + 42 * dp * s, top + 30 * dp * s, 84 * dp * s, 40 * dp * s);
            pill(K_R, w - 12 * dp - 42 * dp * s, top + 30 * dp * s, 84 * dp * s, 40 * dp * s);
            pill(K_MENU, w / 2f - 38 * dp, top + 30 * dp * s, 64 * dp, 32 * dp);
            pill(K_FF, w / 2f + 38 * dp, top + 30 * dp * s, 64 * dp, 32 * dp);
            circle(K_DPAD, 18 * dp + 72 * dp * s, mid, 72 * dp * s);
            circle(K_A, w - 18 * dp - 36 * dp * s, mid - 24 * dp * s, 36 * dp * s);
            circle(K_B, w - 18 * dp - 36 * dp * s - 84 * dp * s, mid + 26 * dp * s, 36 * dp * s);
            float by = Math.min(h - 30 * dp * s, mid + 120 * dp * s);
            pill(K_SELECT, w / 2f - 44 * dp * s, by, 76 * dp * s, 30 * dp * s);
            pill(K_START, w / 2f + 44 * dp * s, by, 76 * dp * s, 30 * dp * s);
        } else {        // landscape
            int gw = Math.min(w, h * 3 / 2), gh = gw * 2 / 3;
            int gx = (w - gw) / 2, gy = (h - gh) / 2;
            game.set(gx, gy, gx + gw, gy + gh);
            float s = Math.max(0.7f, Math.min(1.4f, h / (360 * dp)));
            float side = Math.max(gx, 90 * dp * s);           // centre column of each side
            float lx = Math.min(side / 2 + 40 * dp * s, 20 * dp + 72 * dp * s);
            float rx = w - lx;
            pill(K_L, 12 * dp + 42 * dp * s, 26 * dp * s, 84 * dp * s, 40 * dp * s);
            pill(K_R, w - 12 * dp - 42 * dp * s, 26 * dp * s, 84 * dp * s, 40 * dp * s);
            pill(K_MENU, 12 * dp + 32 * dp, 26 * dp * s + 48 * dp * s, 64 * dp, 30 * dp);
            pill(K_FF, w - 12 * dp - 32 * dp, 26 * dp * s + 48 * dp * s, 64 * dp, 30 * dp);
            circle(K_DPAD, lx, h * 0.58f, 72 * dp * s);
            circle(K_A, rx + 42 * dp * s, h * 0.58f - 26 * dp * s, 34 * dp * s);
            circle(K_B, rx - 42 * dp * s, h * 0.58f + 26 * dp * s, 34 * dp * s);
            pill(K_SELECT, 12 * dp + 40 * dp * s, h - 24 * dp * s, 76 * dp * s, 30 * dp * s);
            pill(K_START, w - 12 * dp - 40 * dp * s, h - 24 * dp * s, 76 * dp * s, 30 * dp * s);
        }
    }

    @Override
    protected void onDraw(Canvas c) {
        if (hiddenByPad) return;
        float o = opacity / 100f;
        line.setColor(0xFFFFFFFF);
        line.setAlpha((int) (150 * o));
        text.setColor(0xFFFFFFFF);
        text.setAlpha((int) (210 * o));
        for (int k = 0; k < N; k++) {
            RectF b = box[k];
            if (opacity <= 0 && k != K_MENU) continue;   // hidden: keep only the menu button
            if (opacity <= 0) { o = 0.5f; line.setAlpha(75); text.setAlpha(105); }
            boolean on = k == K_FF ? ffOn : (k == K_DPAD ? (mask & 0xF0) != 0 : (mask & BIT[k]) != 0);
            fill.setColor(on ? 0xFFFFFFFF : 0xFF808080);
            fill.setAlpha((int) ((on ? 110 : 55) * o));
            if (k == K_DPAD) {
                drawDpad(c, b, o);
                continue;
            }
            if (round[k]) {
                c.drawOval(b, fill);
                c.drawOval(b, line);
            } else {
                float r = b.height() / 2;
                c.drawRoundRect(b, r, r, fill);
                c.drawRoundRect(b, r, r, line);
            }
            text.setTextSize(Math.min(b.height() * (round[k] ? 0.45f : 0.42f), b.width() / Math.max(2, LABEL[k].length()) * 1.3f));
            c.drawText(LABEL[k], b.centerX(), b.centerY() - (text.descent() + text.ascent()) / 2, text);
        }
    }

    private void drawDpad(Canvas c, RectF b, float o) {
        float cx = b.centerX(), cy = b.centerY(), r = b.width() / 2, t = r * 0.36f;
        fill.setColor(0xFF808080);
        fill.setAlpha((int) (55 * o));
        c.drawOval(b, fill);
        c.drawOval(b, line);
        int[] dir = {NativeCore.UP, NativeCore.DOWN, NativeCore.LEFT, NativeCore.RIGHT};
        float[][] arm = {{cx - t, cy - r * 0.92f, cx + t, cy - t}, {cx - t, cy + t, cx + t, cy + r * 0.92f},
                {cx - r * 0.92f, cy - t, cx - t, cy + t}, {cx + t, cy - t, cx + r * 0.92f, cy + t}};
        for (int i = 0; i < 4; i++) {
            boolean on = (mask & dir[i]) != 0;
            fill.setColor(on ? 0xFFFFFFFF : 0xFFB0B0B0);
            fill.setAlpha((int) ((on ? 150 : 70) * o));
            c.drawRoundRect(arm[i][0], arm[i][1], arm[i][2], arm[i][3], t * 0.4f, t * 0.4f, fill);
        }
    }

    private int hit(float x, float y, boolean down) {
        float pad = 10 * dp;
        for (int k = 0; k < N; k++) {
            RectF b = box[k];
            if (k == K_DPAD) {
                float dx = x - b.centerX(), dy = y - b.centerY(), r = b.width() / 2;
                float d = (float) Math.hypot(dx, dy);
                if (d > r * 1.45f) continue;
                if (d < r * 0.18f) return 0;
                double a = Math.toDegrees(Math.atan2(dy, dx));   // 0 = right, 90 = down
                int m = 0;
                if (a > -67.5 && a < 67.5) m |= NativeCore.RIGHT;
                if (a > 22.5 && a < 157.5) m |= NativeCore.DOWN;
                if (a > 112.5 || a < -112.5) m |= NativeCore.LEFT;
                if (a > -157.5 && a < -22.5) m |= NativeCore.UP;
                return m;
            }
            if (k == K_MENU || k == K_FF) {
                if (down && b.left - pad < x && x < b.right + pad && b.top - pad < y && y < b.bottom + pad)
                    return k == K_MENU ? -1 : -2;
                continue;
            }
            if (round[k]) {
                float r = b.width() / 2 * 1.3f;
                if (Math.hypot(x - b.centerX(), y - b.centerY()) < r) return BIT[k];
            } else if (b.left - pad < x && x < b.right + pad && b.top - pad < y && y < b.bottom + pad) {
                return BIT[k];
            }
        }
        return 0;
    }

    @Override
    public boolean onTouchEvent(MotionEvent e) {
        int act = e.getActionMasked();
        if (act == MotionEvent.ACTION_DOWN && hiddenByPad) { hiddenByPad = false; invalidate(); }
        if (act == MotionEvent.ACTION_DOWN || act == MotionEvent.ACTION_POINTER_DOWN) {
            int i = e.getActionIndex();
            int h = hit(e.getX(i), e.getY(i), true);
            if (h == -1 && listener != null) { performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY); listener.onMenu(); }
            if (h == -2 && listener != null) { performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY); listener.onFastForward(); }
        }
        int m = 0;
        if (act != MotionEvent.ACTION_CANCEL) {
            int skip = (act == MotionEvent.ACTION_UP || act == MotionEvent.ACTION_POINTER_UP) ? e.getActionIndex() : -1;
            for (int i = 0; i < e.getPointerCount(); i++) {
                if (i == skip) continue;
                int h = hit(e.getX(i), e.getY(i), false);
                if (h > 0) m |= h;
            }
        }
        if (m != mask) {
            if ((m & ~mask) != 0) performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY);
            mask = m;
            if (listener != null) listener.onInput(m);
            invalidate();
        }
        return true;
    }
}
