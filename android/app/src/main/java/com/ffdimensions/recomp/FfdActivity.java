package com.ffdimensions.recomp;

import android.app.AlertDialog;
import android.app.Dialog;
import android.content.Context;
import android.content.DialogInterface;
import android.content.Intent;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.graphics.Color;
import android.graphics.PorterDuff;
import android.graphics.drawable.Drawable;
import android.os.Bundle;
import android.util.SparseArray;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.ViewGroup;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import com.ffdimensions.recomp.touch.TouchOverlayController;

import org.libsdl.app.SDLActivity;

/**
 * The app's activity: SDL's, with one change. SDL3's Android message box has no ScrollView, so on a landscape phone a long text
 * pushed the buttons off the screen and a touch-only player could not continue (docs/LAUNCHER.md, owner decision 12-10).
 * messageboxCreateAndShow below is SDL's version (same buttons, ids, flags, ENTER/ESCAPE keys, same result signalling through
 * messageboxSelection and the dismiss listener) with the text inside a ScrollView of capped height, so the button row always stays
 * on screen. Any exception falls back to SDL's own version. Libraries and entry point are not overridden (SDL3 then main).
 */
public class FfdActivity extends SDLActivity {

    /**
     * The on-screen gamepad (v0.1.2, owner): com.ffdimensions.recomp.touch, written by epic-ship-it for
     * Goemon64Recomp-Android (#25) and ported here from Hybrid Heaven: Recompiled; docs/TOUCH-CONTROLS.md. Null until onCreate has
     * SDL's layout, and when SDL's onCreate bailed out early.
     */
    private TouchOverlayController touchOverlay;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        /* v0.1.5 #13 (RP5 bottom black strip): without FLAG_DRAWS_SYSTEM_BAR_BACKGROUNDS the DecorView paints a black "legacy" navigation
         * bar background over the bottom inset (54 px on the RP5, also with the bar hidden). SDL's surface alone never showed it, but the
         * touch overlay view makes the window draw on top of the game. Drawing the bar backgrounds ourselves (transparent), as the original
         * game's app does, leaves the whole screen to the picture. */
        android.view.Window w = getWindow();
        w.addFlags(android.view.WindowManager.LayoutParams.FLAG_DRAWS_SYSTEM_BAR_BACKGROUNDS);
        w.setNavigationBarColor(android.graphics.Color.TRANSPARENT);
        w.setStatusBarColor(android.graphics.Color.TRANSPARENT);
        View content = getContentView();
        if (content instanceof ViewGroup) {
            try {
                touchOverlay = new TouchOverlayController(this);
                touchOverlay.attachTo((ViewGroup) content);
            } catch (RuntimeException e) {
                touchOverlay = null;  /* no overlay rather than no game */
            }
        }
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (touchOverlay != null) touchOverlay.onResume();
        hideSystemBars();
    }

    /**
     * v0.1.5 (ORCH 12-14): the navigation bar sometimes came up at a launch and stayed (Android's gesture handle over the picture on the RP5):
     * SDL hides the bars when its window goes fullscreen and re-hides them only on a visibility-change event. Re-assert immersive at every
     * resume and focus gain (the standard pattern); a swipe from the edge still shows them for a moment. SDL's own handling stays.
     */
    private void hideSystemBars() {
        if (!mFullscreenModeActive) return;  /* SDL's state: windowed (never on this app) keeps its bars */
        android.view.Window w = getWindow();
        if (w == null) return;
        if (android.os.Build.VERSION.SDK_INT >= 30) {
            android.view.WindowInsetsController c = w.getInsetsController();
            if (c != null) {
                c.setSystemBarsBehavior(android.view.WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
                c.hide(android.view.WindowInsets.Type.systemBars());
            }
        } else {
            w.getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                    | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                    | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_STABLE);
        }
    }

    /**
     * v0.1.5 (ORCH 12-14): "Quit the game" ends SDL's main(); SDL then finishes the activity but keeps the process. The next launch
     * found the native code already run (SDL's run counter) and SDL's onCreate called System.exit(0) itself: that launch closed at once and
     * only the one after started. When main() has finished, the process goes with the activity, so the next launch is a clean start.
     */
    @Override
    protected void onDestroy() {
        super.onDestroy();
        if (mSDLMainFinished) {
            android.util.Log.v("FFD", "main() finished: process exits with the activity");
            System.exit(0);
        }
    }

    @Override
    protected void onPause() {
        // before super: anything held on the overlay is released while the native side still listens
        if (touchOverlay != null) touchOverlay.onPause();
        super.onPause();
    }

    /* Gamepad sniffing for the overlay's Auto mode (hide once a pad is used): look only, SDL handles the event. */
    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        if (touchOverlay != null) touchOverlay.noteInputEvent(event);
        return super.dispatchKeyEvent(event);
    }

    @Override
    public boolean dispatchGenericMotionEvent(MotionEvent event) {
        if (touchOverlay != null) touchOverlay.noteInputEvent(event);
        return super.dispatchGenericMotionEvent(event);
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (!hasFocus && touchOverlay != null) touchOverlay.view().release();  /* a shade or dialog: fingers have left the glass */
        if (hasFocus) hideSystemBars();
    }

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

    /**
     * The one-button import (src/host/import.c android_installed): the Google Play game on this device, read only. Returns its
     * versionName, then its base APK and its split APKs, one per line; null when it is not installed (or not visible).
     */
    /* v0.5.0 frame rate (src/host/winopts.c, JNI): the display's current refresh, the refresh rates its modes offer, and asking for one
     * (WindowManager.LayoutParams.preferredRefreshRate; 0 = the system's choice). The RP5 offers 60 and 120. */
    public float currentRefreshRate() {
        try { return getWindowManager().getDefaultDisplay().getRefreshRate(); } catch (Exception e) { return 0; }
    }
    public float[] refreshRates() {
        try {
            android.view.Display.Mode[] modes = getWindowManager().getDefaultDisplay().getSupportedModes();
            android.view.Display.Mode cur = getWindowManager().getDefaultDisplay().getMode();
            java.util.TreeSet<Integer> set = new java.util.TreeSet<>();
            for (android.view.Display.Mode m : modes)  /* the current resolution's modes only: a mode change must not change the size */
                if (m.getPhysicalWidth() == cur.getPhysicalWidth() && m.getPhysicalHeight() == cur.getPhysicalHeight()) set.add(Math.round(m.getRefreshRate()));
            float[] out = new float[set.size()];
            int i = 0;
            for (int r : set) out[i++] = r;
            return out;
        } catch (Exception e) { return new float[0]; }
    }
    public void askRefreshRate(final float hz) {
        runOnUiThread(new Runnable() { public void run() {
            try {
                android.view.WindowManager.LayoutParams lp = getWindow().getAttributes();
                lp.preferredRefreshRate = hz;
                getWindow().setAttributes(lp);
            } catch (Exception e) { }
        } });
    }

    public String installedGame() {
        try {
            PackageManager pm = getPackageManager();
            String pkg = "com.square_enix.android_googleplay.ffl_gp";
            ApplicationInfo ai = pm.getApplicationInfo(pkg, 0);
            PackageInfo pi = pm.getPackageInfo(pkg, 0);
            StringBuilder sb = new StringBuilder(pi.versionName == null ? "?" : pi.versionName).append('\n').append(ai.sourceDir);
            if (ai.splitSourceDirs != null) for (String p : ai.splitSourceDirs) sb.append('\n').append(p);
            return sb.toString();
        } catch (Exception e) {
            return null;
        }
    }

    /**
     * The game's own icon (owner 12-15; src/host/gameicon.c): ic_launcher.png that the import took from the player's own Google Play files
     * (never shipped with this app). Android cannot change the launcher icon at runtime, so it becomes the recents / task-switcher icon.
     * Called from the native thread; true = the file decoded.
     */
    public boolean setGameIcon(String path) {
        final android.graphics.Bitmap b = android.graphics.BitmapFactory.decodeFile(path);
        if (b == null) return false;
        runOnUiThread(new Runnable() {
            @Override
            public void run() {
                try {
                    setTaskDescription(new android.app.ActivityManager.TaskDescription(null, b));
                } catch (RuntimeException e) {
                    /* the default icon stays */
                }
            }
        });
        return true;
    }

    /**
     * F1 > Game > Home-screen shortcut, and the one-time offer after an import (gameicon.c): asks the launcher to pin a shortcut that starts
     * this app, with the game's icon (72 x 72, scaled to 192 nearest: pixel art). The user confirms in the system dialog. The pinned
     * shortcut keeps working after an app update (it names this activity). False = the launcher offers no pinned shortcuts.
     */
    public boolean pinGameShortcut(String path) {
        android.content.pm.ShortcutManager sm = getSystemService(android.content.pm.ShortcutManager.class);
        if (sm == null || !sm.isRequestPinShortcutSupported()) return false;
        android.graphics.Bitmap b = android.graphics.BitmapFactory.decodeFile(path);
        if (b == null) return false;
        android.graphics.Bitmap big = android.graphics.Bitmap.createScaledBitmap(b, 192, 192, false);
        Intent i = new Intent(Intent.ACTION_MAIN);
        i.addCategory(Intent.CATEGORY_LAUNCHER);
        i.setClass(this, FfdActivity.class);
        i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_RESET_TASK_IF_NEEDED);
        CharSequence label = getApplicationInfo().loadLabel(getPackageManager());
        android.content.pm.ShortcutInfo si = new android.content.pm.ShortcutInfo.Builder(this, "game-icon")
                .setShortLabel(label)
                .setLongLabel(label)
                .setIcon(android.graphics.drawable.Icon.createWithBitmap(big))
                .setIntent(i)
                .build();
        try {
            return sm.requestPinShortcut(si, null);
        } catch (RuntimeException e) {
            return false;
        }
    }

    /**
     * Export save (src/host/import.c export_save_file): SDL's save dialog starts the system "create document" screen without a file
     * name. Suggest one, so the user only has to tap Save.
     */
    @Override
    public void startActivityForResult(Intent intent, int requestCode) {
        if (intent != null && Intent.ACTION_CREATE_DOCUMENT.equals(intent.getAction()) && !intent.hasExtra(Intent.EXTRA_TITLE))
            intent.putExtra(Intent.EXTRA_TITLE, "ffd-save.bin");
        super.startActivityForResult(intent, requestCode);
    }
}
