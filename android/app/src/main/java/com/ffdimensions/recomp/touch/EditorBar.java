package com.ffdimensions.recomp.touch;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.PixelFormat;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.view.Gravity;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;

/**
 * The bar of the layout editor in the look of the game's own touch windows (owner 12-28): a blue window with the white rounded frame, and the
 * buttons of the map page (src/host/bluepage.c window_fill, mappage.c foot).
 *
 * <p>All buttons are 48 dp high. The bar is as wide as its longest words need, so it stays still while the words change; on a narrow screen only
 * the words get smaller.
 */
final class EditorBar extends LinearLayout {
    private static final int KEY_H = 48, KEY_W = 50, GAP = 8, EDGE = 12, WORDS_MIN = 90;
    static final int SHADOW = 0xff04061e;  /* behind every word, as on the settings pages (bluepage.c C_SHADOW) */
    private static final int WHITE = 0xffffffff, GREY = 0xff44464e;
    private static Typeface font;

    private static int top() {  /* Menu colour */
        return NativeTouch.windowColour(false, 0xff2c3eb0);
    }

    private static int bottom() {
        return NativeTouch.windowColour(true, 0xff080c3e);
    }

    static Box window(Context c) {
        return new Box(c, 9, top(), bottom());
    }

    final Words words;
    final Key smaller, bigger, reset, side, done;

    /** @param names what the second line can say, for the width */
    EditorBar(Context c, String first, String[] names) {
        super(c);
        setOrientation(HORIZONTAL);
        setGravity(Gravity.CENTER_VERTICAL);
        setBackground(window(c));
        final int e = dp(c, EDGE);
        setPadding(dp(c, 16), e, e, e);
        words = new Words(c, first, names);
        addView(words, new LayoutParams(LayoutParams.WRAP_CONTENT, dp(c, KEY_H), 0));
        smaller = key("\u2212", Key.MINUS, KEY_W, 16);
        bigger = key("+", Key.PLUS, KEY_W, GAP);
        reset = key("Reset", Key.WORD, 84, 2 * GAP);
        side = key("Move this bar", Key.UP, KEY_W, GAP);
        done = key("Done", Key.WORD, 92, 2 * GAP);
        done.strong = true;
    }

    private Key key(String word, int shape, int width, int before) {
        Key k = new Key(getContext(), word, shape);
        LayoutParams lp = new LayoutParams(dp(getContext(), width), dp(getContext(), KEY_H));
        lp.leftMargin = dp(getContext(), before);
        addView(k, lp);
        return k;
    }

    @Override
    protected void onMeasure(int width, int height) {  /* the words get what the buttons leave */
        int keys = getPaddingLeft() + getPaddingRight();
        for (int i = 1; i < getChildCount(); i++) {
            LayoutParams lp = (LayoutParams) getChildAt(i).getLayoutParams();
            keys += lp.width + lp.leftMargin;
        }
        final int free = MeasureSpec.getMode(width) == MeasureSpec.UNSPECIFIED ? Integer.MAX_VALUE : MeasureSpec.getSize(width) - keys;
        words.getLayoutParams().width = Math.min(words.wanted(), Math.max(free, dp(getContext(), WORDS_MIN)));
        super.onMeasure(width, height);
    }

    /** A touch on the bar between its buttons is the bar's, not a control's below it. */
    @Override
    public boolean onTouchEvent(android.view.MotionEvent event) {
        return true;
    }

    private static int lit(int a) {  /* the same colour, as bright as it goes up to 1.5 times */
        final int most = Math.max(a >> 16 & 0xff, Math.max(a >> 8 & 0xff, a & 0xff));
        final float k = Math.min(1.5f, 255f / Math.max(most, 1));
        return 0xff000000 | (int) ((a >> 16 & 0xff) * k) << 16 | (int) ((a >> 8 & 0xff) * k) << 8 | (int) ((a & 0xff) * k);
    }

    private static int mix(int a, int b, float part) {  /* that part of b in a */
        int c = 0xff;
        for (int s = 16; s >= 0; s -= 8) {
            c = c << 8 | Math.round((a >> s & 0xff) * (1 - part) + (b >> s & 0xff) * part);
        }
        return c;
    }

    private static double lightness(int a) {  /* 0 .. 1, as the eye sees it: white words need less than .3 (3 : 1) */
        return .2126 * Math.pow((a >> 16 & 0xff) / 255., 2.2) + .7152 * Math.pow((a >> 8 & 0xff) / 255., 2.2) + .0722 * Math.pow((a & 0xff) / 255., 2.2);
    }

    static int dp(Context c, float v) {
        return Math.round(v * c.getResources().getDisplayMetrics().density);
    }

    static Typeface font(Context c) {  /* the game's */
        if (font == null) {
            try {
                font = Typeface.createFromAsset(c.getAssets(), "fonts/NotoSans-Regular.ttf");
            } catch (RuntimeException e) {
                font = Typeface.SANS_SERIF;
            }
        }
        return font;
    }

    private static Paint text(Context c, float sp) {
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        p.setTypeface(font(c));
        p.setTextSize(dp(c, sp));
        return p;
    }

    private static void shaded(Canvas canvas, String s, float x, float y, Paint p, int colour, float off) {
        p.setColor(SHADOW);
        canvas.drawText(s, x + off, y + off, p);
        p.setColor(colour);
        canvas.drawText(s, x, y, p);
    }

    /** The two lines on the left. */
    static final class Words extends View {
        private final Paint paint;
        private final String first;
        private final int wanted;
        private String second = "";

        Words(Context c, String first, String[] names) {
            super(c);
            this.first = first;
            paint = text(c, 15);
            float w = paint.measureText(first);
            for (String n : names) {
                w = Math.max(w, paint.measureText(n));
            }
            wanted = (int) Math.ceil(w) + dp(c, 2);
        }

        int wanted() {
            return wanted;
        }

        void say(String s) {
            second = s;
            setContentDescription(first + ". " + s);
            invalidate();
        }

        @Override
        protected void onDraw(Canvas canvas) {
            final float off = dp(getContext(), 1), room = getWidth() - off;
            float size = dp(getContext(), 15);
            paint.setTextSize(size);
            final float w = Math.max(paint.measureText(first), paint.measureText(second));
            if (w > room) {
                paint.setTextSize(size * room / w);
            }
            final Paint.FontMetrics m = paint.getFontMetrics();
            final float line = dp(getContext(), 21), y = getHeight() / 2f - (m.ascent + m.descent) / 2 - line / 2;
            shaded(canvas, first, 0, y, paint, 0xffffffff, off);
            shaded(canvas, second, 0, y + line, paint, 0xffd4d6e0, off);
        }
    }

    /** One button. */
    static final class Key extends Button {
        static final int WORD = 0, MINUS = 1, PLUS = 2, UP = 3, DOWN = 4;
        private final Paint paint;
        private final Path path = new Path();
        private final String word;
        private final int top = top(), bottom = bottom();
        private int shape;
        boolean strong;  /* lighter than the others */
        boolean quiet;   /* grey as if it could not be used: the choice that is not on */

        Key(Context c, String word, int shape) {
            super(c);
            this.word = word;
            this.shape = shape;
            paint = text(c, 17);
            setBackground(null);
            setDefaultFocusHighlightEnabled(false);  /* (it turns lighter) */
            setStateListAnimator(null);
            setPadding(0, 0, 0, 0);
            setContentDescription(word);
        }

        void shape(int s) {
            shape = s;
            invalidate();
        }

        @Override
        protected void drawableStateChanged() {
            super.drawableStateChanged();
            invalidate();
        }

        @Override
        protected void onDraw(Canvas canvas) {
            final boolean down = isEnabled() && isPressed(), on = isEnabled() && !quiet || down, light = strong || isFocused() && !isInTouchMode();
            final Box box = !on && !(light && quiet) ? new Box(getContext(), 7, mix(mix(top, bottom, .5f), GREY, .4f), mix(bottom, GREY, .25f), mix(top, 0xffa0a0a0, .7f))
                    : down ? new Box(getContext(), 7, mix(top, WHITE, .9f), mix(top, WHITE, .65f))
                    : light ? new Box(getContext(), 7, mix(lit(top), WHITE, .22f), mix(top, bottom, .1f)) : new Box(getContext(), 7, top, bottom);
            box.setBounds(0, 0, getWidth(), getHeight());
            box.draw(canvas);
            final int dark = mix(bottom, 0xff000000, .3f);
            /* the chosen one in a light Menu colour is too light for white words */
            final boolean pale = light && !down && on && lightness(mix(mix(lit(top), WHITE, .22f), mix(top, bottom, .1f), .5f)) > .3f;
            final int colour = !on ? mix(top, light ? WHITE : 0xffa0a0a0, .7f) : down || pale ? dark : WHITE;
            final float x = getWidth() / 2f, y = getHeight() / 2f, off = down || pale ? 0 : dp(getContext(), 1);
            if (shape == WORD) {
                float size = dp(getContext(), 17);
                paint.setTextSize(size);
                final float w = paint.measureText(word), room = getWidth() - dp(getContext(), 16);
                if (w > room) {
                    paint.setTextSize(size * room / w);
                }
                final Paint.FontMetrics m = paint.getFontMetrics();
                shaded(canvas, word, x - paint.measureText(word) / 2, y - (m.ascent + m.descent) / 2, paint, colour, off);
                return;
            }
            for (int pass = off > 0 ? 0 : 1; pass < 2; pass++) {
                final float d = pass == 0 ? off : 0;
                paint.setColor(pass == 0 ? SHADOW : colour);
                sign(canvas, x + d, y + d);
            }
        }

        private void sign(Canvas canvas, float x, float y) {
            final float a = dp(getContext(), 8), t = dp(getContext(), 1.25f);
            if (shape == MINUS || shape == PLUS) {
                canvas.drawRect(x - a, y - t, x + a, y + t, paint);
                if (shape == PLUS) {
                    canvas.drawRect(x - t, y - a, x + t, y + a, paint);
                }
                return;
            }
            final float h = dp(getContext(), 6) * (shape == UP ? 1 : -1);  /* the arrow of "More areas" */
            path.rewind();
            path.moveTo(x, y - h);
            path.lineTo(x + a, y + h);
            path.lineTo(x - a, y + h);
            path.close();
            canvas.drawPath(path, paint);
        }
    }

    /** The blue box with the white frame. */
    static final class Box extends Drawable {
        private final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final RectF r = new RectF();
        private final float radius, unit;
        private final int top, bottom, frame;

        Box(Context c, float radiusDp, int top, int bottom) {
            this(c, radiusDp, top, bottom, 0xffffffff);
        }

        Box(Context c, float radiusDp, int top, int bottom, int frame) {
            unit = c.getResources().getDisplayMetrics().density;
            radius = radiusDp * unit;
            this.top = top;
            this.bottom = bottom;
            this.frame = frame;
        }

        private void ring(Canvas canvas, float in, int colour) {
            r.set(getBounds());
            r.inset(in, in);
            p.setColor(colour);
            canvas.drawRoundRect(r, radius - in, radius - in, p);
        }

        @Override
        public void draw(Canvas canvas) {
            ring(canvas, 0, 0xff60688c);
            ring(canvas, .6f * unit, frame);
            ring(canvas, 2.2f * unit, 0xff969ebe);
            final float in = 2.8f * unit;  /* from the frame's inner edge, as bluepage.c window_fill */
            p.setShader(new LinearGradient(0, getBounds().top + in, 0, getBounds().bottom - in, top, bottom, Shader.TileMode.CLAMP));
            ring(canvas, in, 0xffffffff);
            p.setShader(null);
        }

        @Override
        public void setAlpha(int alpha) {}

        @Override
        public void setColorFilter(android.graphics.ColorFilter filter) {}

        @Override
        public int getOpacity() {
            return PixelFormat.TRANSLUCENT;
        }
    }
}
