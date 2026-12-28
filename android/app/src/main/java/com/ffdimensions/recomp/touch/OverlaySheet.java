package com.ffdimensions.recomp.touch;

import android.app.Dialog;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Shader;
import android.graphics.drawable.ColorDrawable;
import android.view.Gravity;
import android.view.ViewGroup;
import android.view.Window;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.TextView;

/**
 * "On-screen controls" (hold the menu handle) in the look of the game's touch windows (owner 12-28), with the parts of the settings pages: the
 * game's slider with its number, "On | Off" for a check box. The pieces are those of {@link EditorBar}.
 */
final class OverlaySheet extends Dialog {
    interface OnOpacity {
        void set(float value);
    }

    interface OnHaptics {
        void set(boolean on);
    }

    private static final int WIDTH = 470, EDGE = 18, KEY_H = 48;

    private final LinearLayout root;
    private final int white = 0xffffffff, soft = 0xffd4d6e0;

    OverlaySheet(Context c, float opacity, float least, float most, OnOpacity onOpacity, boolean haptics, OnHaptics onHaptics, Runnable edit) {
        super(c);
        requestWindowFeature(Window.FEATURE_NO_TITLE);
        root = new LinearLayout(c);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setPadding(dp(EDGE), dp(EDGE - 4), dp(EDGE), dp(EDGE));

        root.addView(words("On-screen controls", 20, white));
        root.addView(words("Show / hide and size: Settings (tap \u2630) \u2192 Controls", 14, soft));

        final TextView number = words("", 16, white);
        number.setGravity(Gravity.END | Gravity.CENTER_VERTICAL);
        final Slider slider = new Slider(c);
        slider.setMax(100);
        slider.setProgress(Math.round((opacity - least) / (most - least) * 100));
        number.setText(Math.round(opacity * 100) + "%");
        slider.setContentDescription("Opacity");
        slider.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override
            public void onProgressChanged(SeekBar b, int progress, boolean fromUser) {
                final float v = least + (most - least) * (progress / 100f);
                number.setText(Math.round(v * 100) + "%");
                if (fromUser) {
                    onOpacity.set(v);
                }
            }

            @Override
            public void onStartTrackingTouch(SeekBar b) {}

            @Override
            public void onStopTrackingTouch(SeekBar b) {}
        });
        LinearLayout row = row("Opacity", 12);
        row.addView(slider, new LinearLayout.LayoutParams(0, dp(KEY_H), 1));
        row.addView(number, new LinearLayout.LayoutParams(dp(54), dp(KEY_H)));

        final EditorBar.Key on = key("On"), off = key("Off");
        on.quiet = !haptics;
        off.quiet = haptics;
        on.setContentDescription("Vibrate on press: On");
        off.setContentDescription("Vibrate on press: Off");
        on.setOnClickListener(v -> choose(on, off, true, onHaptics));
        off.setOnClickListener(v -> choose(off, on, false, onHaptics));
        row = row("Vibrate on press", 8);
        row.addView(on, half(0));
        row.addView(off, half(8));

        final EditorBar.Key close = key("Close"), layout = key("Edit layout\u2026");
        close.setOnClickListener(v -> dismiss());
        layout.setOnClickListener(v -> {
            dismiss();
            edit.run();
        });
        row = row(null, 16);
        row.addView(close, half(0));
        row.addView(layout, half(10));

        ScrollView all = new ScrollView(c);  /* (only scrolls on a screen lower than about 270 dp) */
        all.setBackground(EditorBar.window(c));
        all.addView(root);
        setContentView(all);
        final Window w = getWindow();
        if (w != null) {
            w.setBackgroundDrawable(new ColorDrawable(0));
            w.setLayout(Math.min(dp(WIDTH), c.getResources().getDisplayMetrics().widthPixels - dp(24)), ViewGroup.LayoutParams.WRAP_CONTENT);
        }
    }

    private static void choose(EditorBar.Key now, EditorBar.Key other, boolean on, OnHaptics to) {
        now.quiet = false;
        other.quiet = true;
        now.invalidate();
        other.invalidate();
        to.set(on);
    }

    private int dp(float v) {
        return EditorBar.dp(getContext(), v);
    }

    private TextView words(String s, float size, int colour) {
        TextView t = new TextView(getContext());
        t.setTypeface(EditorBar.font(getContext()));
        t.setTextSize(android.util.TypedValue.COMPLEX_UNIT_PX, dp(size));  /* (as the bar and the game: not the system's font size) */
        t.setTextColor(colour);
        t.setShadowLayer(.5f, dp(1), dp(1), EditorBar.SHADOW);
        t.setIncludeFontPadding(false);
        t.setPadding(0, dp(3), dp(4), dp(3));
        t.setText(s);
        return t;
    }

    private LinearLayout row(String name, int before) {
        LinearLayout r = new LinearLayout(getContext());
        r.setOrientation(LinearLayout.HORIZONTAL);
        r.setGravity(Gravity.CENTER_VERTICAL);
        if (name != null) {
            TextView t = words(name, 16, white);
            t.setMaxLines(2);
            r.addView(t, new LinearLayout.LayoutParams(dp(140), ViewGroup.LayoutParams.WRAP_CONTENT));
        }
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, dp(KEY_H));
        lp.topMargin = dp(before);
        root.addView(r, lp);
        return r;
    }

    private EditorBar.Key key(String word) {
        return new EditorBar.Key(getContext(), word, EditorBar.Key.WORD);
    }

    private LinearLayout.LayoutParams half(int before) {
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(0, dp(KEY_H), 1);
        lp.leftMargin = dp(before);
        return lp;
    }

    /** The game's slider (src/host/settings_touch.inc v2t_slider): a black groove, filled from teal to white, and a light block. */
    private static final class Slider extends SeekBar {
        private static final int KNOB = 24, HEIGHT = 32;
        private final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);

        Slider(Context c) {
            super(c);
            final int side = EditorBar.dp(c, KNOB / 2f + 3);
            setBackground(null);
            setDefaultFocusHighlightEnabled(false);  /* (the frame turns white) */
            setThumb(new ColorDrawable(0));
            setThumbOffset(0);
            setPadding(side, 0, side, 0);
        }

        private float dp(float v) {
            return EditorBar.dp(getContext(), v);
        }

        @Override
        protected void onDraw(Canvas canvas) {
            final float t = (getHeight() - dp(HEIGHT)) / 2, b = t + dp(HEIGHT), w = getWidth(), side = getPaddingLeft();
            final float x = side + (w - 2 * side) * getProgress() / getMax(), half = dp(KNOB / 2f), in = dp(2);
            p.setColor(isFocused() && !isInTouchMode() ? 0xffffffff : 0xff969ebe);
            canvas.drawRoundRect(0, t, w, b, dp(4), dp(4), p);
            p.setColor(0xff000000);
            canvas.drawRoundRect(dp(1.5f), t + dp(1.5f), w - dp(1.5f), b - dp(1.5f), dp(3), dp(3), p);
            p.setShader(new LinearGradient(in, 0, w - in, 0, 0xff00c8c8, 0xffffffff, Shader.TileMode.CLAMP));
            canvas.drawRect(in + dp(1), t + in + dp(1), x, b - in - dp(1), p);
            p.setShader(null);
            p.setColor(0xff60688c);
            canvas.drawRoundRect(x - half, t + in, x + half, b - in, dp(3), dp(3), p);
            p.setShader(new LinearGradient(0, t, 0, b, 0xffffffff, 0xffb8bcc8, Shader.TileMode.CLAMP));
            canvas.drawRoundRect(x - half + dp(1), t + in + dp(1), x + half - dp(1), b - in - dp(1), dp(2), dp(2), p);
            p.setShader(null);
        }
    }
}
