package com.ffdimensions.recomp;

import android.app.AlertDialog;
import android.app.Dialog;
import android.content.Context;
import android.content.DialogInterface;
import android.graphics.Color;
import android.graphics.PorterDuff;
import android.graphics.drawable.Drawable;
import android.os.Bundle;
import android.util.SparseArray;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import org.libsdl.app.SDLActivity;

/**
 * The app's activity: SDL's, with one change. SDL3's Android message box has no ScrollView, so on a landscape phone a long text
 * pushed the buttons off the screen and a touch-only player could not continue (docs/LAUNCHER.md, owner decision 12-10).
 * messageboxCreateAndShow below is SDL's version (same buttons, ids, flags, ENTER/ESCAPE keys, same result signalling through
 * messageboxSelection and the dismiss listener) with the text inside a ScrollView of capped height, so the button row always stays
 * on screen. Any exception falls back to SDL's own version. Libraries and entry point are not overridden (SDL3 then main).
 */
public class FfdActivity extends SDLActivity {

    /** A ScrollView that is never taller than max pixels. */
    private static final class CappedScrollView extends ScrollView {
        private final int max;
        CappedScrollView(Context c, int max) { super(c); this.max = max; }
        @Override
        protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
            int size = View.MeasureSpec.getSize(heightMeasureSpec);
            int cap = size > 0 ? Math.min(size, max) : max;
            super.onMeasure(widthMeasureSpec, View.MeasureSpec.makeMeasureSpec(cap, View.MeasureSpec.AT_MOST));
        }
    }

    @Override
    protected void messageboxCreateAndShow(Bundle args) {
        try {
            showScrollingMessagebox(args);
        } catch (Throwable t) {
            t.printStackTrace();
            super.messageboxCreateAndShow(args);
        }
    }

    private void showScrollingMessagebox(Bundle args) {
        // colors, as SDL's version
        int[] colors = args.getIntArray("colors");
        int backgroundColor = Color.TRANSPARENT;
        int textColor = Color.TRANSPARENT;
        int buttonBackgroundColor = Color.TRANSPARENT;
        if (colors != null) {
            backgroundColor = colors[0];
            textColor = colors[1];
            // colors[2] = button border, colors[4] = selected button: unused by SDL's version too
            buttonBackgroundColor = colors[3];
        }

        // dialog with a listener that wakes up the calling thread (native side blocks on messageboxSelection)
        final AlertDialog dialog = new AlertDialog.Builder(this).create();
        dialog.setTitle(args.getString("title"));
        dialog.setCancelable(false);
        dialog.setOnDismissListener(new DialogInterface.OnDismissListener() {
            @Override
            public void onDismiss(DialogInterface unused) {
                synchronized (messageboxSelection) {
                    messageboxSelection.notify();
                }
            }
        });

        // text, inside a scroll view no taller than about half of the display, so title + buttons always fit
        float density = getResources().getDisplayMetrics().density;
        int pad = (int) (12 * density);
        TextView message = new TextView(this);
        message.setGravity(Gravity.CENTER);
        message.setText(args.getString("message"));
        message.setPadding(pad, pad / 2, pad, pad / 2);
        if (textColor != Color.TRANSPARENT) {
            message.setTextColor(textColor);
        }
        int cap = Math.max((int) (120 * density), getResources().getDisplayMetrics().heightPixels * 45 / 100);
        ScrollView scroll = new CappedScrollView(this, cap);
        scroll.addView(message);

        // buttons: ids, flags and key mapping as SDL's version
        int[] buttonFlags = args.getIntArray("buttonFlags");
        int[] buttonIds = args.getIntArray("buttonIds");
        String[] buttonTexts = args.getStringArray("buttonTexts");
        final SparseArray<Button> mapping = new SparseArray<Button>();
        LinearLayout buttons = new LinearLayout(this);
        buttons.setOrientation(LinearLayout.HORIZONTAL);
        buttons.setGravity(Gravity.CENTER);
        for (int i = 0; i < buttonTexts.length; ++i) {
            Button button = new Button(this);
            final int id = buttonIds[i];
            button.setOnClickListener(new View.OnClickListener() {
                @Override
                public void onClick(View v) {
                    messageboxSelection[0] = id;
                    dialog.dismiss();
                }
            });
            if (buttonFlags[i] != 0) {
                // see SDL_messagebox.h
                if ((buttonFlags[i] & 0x00000001) != 0) {
                    mapping.put(KeyEvent.KEYCODE_ENTER, button);
                }
                if ((buttonFlags[i] & 0x00000002) != 0) {
                    mapping.put(KeyEvent.KEYCODE_ESCAPE, button);
                }
            }
            button.setText(buttonTexts[i]);
            if (textColor != Color.TRANSPARENT) {
                button.setTextColor(textColor);
            }
            if (buttonBackgroundColor != Color.TRANSPARENT) {
                Drawable drawable = button.getBackground();
                if (drawable == null) {
                    button.setBackgroundColor(buttonBackgroundColor);
                } else {
                    drawable.setColorFilter(buttonBackgroundColor, PorterDuff.Mode.MULTIPLY);
                }
            }
            buttons.addView(button);
        }

        LinearLayout content = new LinearLayout(this);
        content.setOrientation(LinearLayout.VERTICAL);
        // weight 1: when the dialog's panel is height-limited (small screens: at 1280x720 the 45% cap alone squashed the button
        // row), LinearLayout shrinks the weighted text instead of the unweighted buttons, which keep their full height
        content.addView(scroll, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT, 1f));
        content.addView(buttons);
        if (backgroundColor != Color.TRANSPARENT) {
            content.setBackgroundColor(backgroundColor);
        }

        dialog.setView(content);
        dialog.setOnKeyListener(new Dialog.OnKeyListener() {
            @Override
            public boolean onKey(DialogInterface d, int keyCode, KeyEvent event) {
                Button button = mapping.get(keyCode);
                if (button != null) {
                    if (event.getAction() == KeyEvent.ACTION_UP) {
                        button.performClick();
                    }
                    return true; // also for ignored actions
                }
                return false;
            }
        });
        dialog.show();
    }
}
