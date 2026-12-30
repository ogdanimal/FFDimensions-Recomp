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

    /**
     * Android destroys the native window as soon as surfaceDestroyed returns, while the game's thread may be presenting a frame to it: that
     * lost the whole graphics device, and the picture stayed black until the app was restarted (M 12-22, RP5: once in 58 trips to the
     * background). The native side finishes that frame first (at most half a second) and stops using the window.
     */
    private static native void nativeWindowGone();

    @Override
    protected org.libsdl.app.SDLSurface createSDLSurface(android.content.Context context) {
        return new FfdSurface(context);
    }

    private static final class FfdSurface extends org.libsdl.app.SDLSurface {
        FfdSurface(android.content.Context context) { super(context); }

        @Override
        public void surfaceDestroyed(android.view.SurfaceHolder holder) {
            try {
                nativeWindowGone();
            } catch (UnsatisfiedLinkError e) {
                /* the native library is not loaded: nothing draws yet */
            }
            super.surfaceDestroyed(holder);
        }
    }

    /**
     * RecompLauncher starts its games with this extra, "1" (its docs/ANDROID.md), as with the environment variable on a computer: it updates them, so
     * the game must not do it itself (src/host/update.c update_begin reads the variable). Any app may send it; all it does is switch that off for one run.
     */
    static final String LAUNCHER = "RECOMPLAUNCHER";
    private boolean fromLauncher;

    /** Only when it is so: the extra being there at all is what counts (startedBy). */
    static Intent passOn(Intent i, boolean launcher) { return launcher ? i.putExtra(LAUNCHER, "1") : i; }

    private void startedBy(Intent i) {
        fromLauncher = false;
        try {
            fromLauncher = i != null && i.hasExtra(LAUNCHER);  /* there at all, whatever its kind: text, number, yes/no */
        } catch (RuntimeException e) { /* extras that can't be read: not the launcher's */ }
        try {
            if (fromLauncher) android.system.Os.setenv(LAUNCHER, "1", true); else android.system.Os.unsetenv(LAUNCHER);
        } catch (android.system.ErrnoException e) {
            android.util.Log.w("FFD", "launcher: " + e);
        }
    }

    /**
     * A running game stays as it was started. Only when Android had ended it in the background, and is making it again from the old intent for this start,
     * does the new one count: it comes before the native code runs.
     */
    @Override
    protected void onNewIntent(Intent i) {
        super.onNewIntent(i);
        if (mSDLThread == null) startedBy(i);
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        startedBy(getIntent());
        NetFetch.appOpen();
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
        front = true;
        if (touchOverlay != null) touchOverlay.onResume();
        hideSystemBars();
        watchSystemBars();
    }

    /**
     * M 12-22: at a cold start the first hide came before SDL's window was fullscreen and did nothing, and Android then kept the bars (the
     * gesture handle over the picture until the first trip to the background). Hide again a few times in the first seconds, only while they
     * are really shown (bars pulled in by a swipe do not count as shown here).
     */
    private void watchSystemBars() {
        if (android.os.Build.VERSION.SDK_INT < 30) return;
        final View v = getWindow().getDecorView();
        for (int ms : new int[] {500, 1500, 3000, 6000, 10000})
            v.postDelayed(() -> {
                android.view.WindowInsets in = v.getRootWindowInsets();
                if (hasWindowFocus() && in != null && in.isVisible(android.view.WindowInsets.Type.navigationBars())) hideSystemBars();
            }, ms);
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
        pixStop = true;
        if (pixState == 1) pixState = 3;
        cuStop = true;
        if (cuState == 1) cuState = 3;
        NetFetch.appClosed();
        super.onDestroy();
        if (mSDLMainFinished) {
            android.util.Log.v("FFD", "main() finished: process exits with the activity");
            System.exit(0);
        }
    }

    /** src/host/reopen_android.c: 1 = the game can close and open again by itself here. */
    public int reopenPossible() {
        try {
            return getPackageManager().getActivityInfo(new android.content.ComponentName(this, ReopenActivity.class), 0).enabled ? 1 : 0;
        } catch (Exception e) {
            return 0;
        }
    }

    /**
     * The game has closed (main() is about to end, on SDL's thread): the black page (ReopenActivity) ends this process and starts the game again.
     * Returns only when that did not happen: 1, or 0 when the player has left the app meanwhile (the next start plays what was chosen).
     */
    public int reopen(boolean run) { return leave(run, null); }

    /** src/host/update_android.c, at the same place: the black page hands the update to Android's installer, or opens the game again when that didn't happen. */
    public int update(String apk) { return leave(false, apk); }

    private int leave(boolean run, String apk) {
        if (!hasWindowFocus() && !front) return 0;
        startActivity(passOn(new Intent(this, ReopenActivity.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK | Intent.FLAG_ACTIVITY_NO_ANIMATION)
                .putExtra(ReopenActivity.PID, android.os.Process.myPid()).putExtra(ReopenActivity.RUN, run).putExtra(ReopenActivity.APK, apk)
                .putExtra(ReopenActivity.AT, android.os.SystemClock.elapsedRealtime()).putExtra("reopened", getIntent().getIntExtra("reopened", 0) + 1), fromLauncher),
                android.app.ActivityOptions.makeCustomAnimation(this, 0, 0).toBundle());
        try {
            Thread.sleep(4000);
        } catch (InterruptedException e) { /* tell the player */ }
        return front ? 1 : 0;
    }

    private volatile boolean front;

    /** src/host/update_android.c: may this app hand something to the installer at all (a managed device may forbid it)? The player's own yes comes later. */
    public int updatePossible() {
        android.os.UserManager u = (android.os.UserManager)getSystemService(USER_SERVICE);
        return u != null && (u.hasUserRestriction(android.os.UserManager.DISALLOW_INSTALL_APPS) || u.hasUserRestriction(android.os.UserManager.DISALLOW_INSTALL_UNKNOWN_SOURCES)
                || (android.os.Build.VERSION.SDK_INT >= 29 && u.hasUserRestriction(android.os.UserManager.DISALLOW_INSTALL_UNKNOWN_SOURCES_GLOBALLY))) ? 0 : reopenPossible();
    }

    /** 0 = this APK is this app, that version, newer than this one, with the same key, and runs on this device; else what doesn't fit. */
    public int updateCheck(String apk, String version) {
        try {
            android.content.pm.PackageManager m = getPackageManager();
            /* the old flag too: Android 10 may leave signingInfo of a package that isn't installed empty (W 12-29) */
            int f = android.content.pm.PackageManager.GET_SIGNING_CERTIFICATES | android.content.pm.PackageManager.GET_SIGNATURES;
            android.content.pm.PackageInfo n = m.getPackageArchiveInfo(apk, f), o = m.getPackageInfo(getPackageName(), f);
            if (n == null || n.applicationInfo == null) return 1;
            if (!getPackageName().equals(n.packageName)) return 2;
            if (n.versionName == null || !(n.versionName.equals(version) || n.versionName.startsWith(version + "-"))) return 3;  /* (0.9.7-perf: the test apps) */
            if (n.getLongVersionCode() <= o.getLongVersionCode()) return 4;
            if (n.applicationInfo.minSdkVersion > android.os.Build.VERSION.SDK_INT) return 5;
            android.content.pm.Signature[] a = n.signingInfo != null ? n.signingInfo.getApkContentsSigners() : n.signatures, b = o.signingInfo != null ? o.signingInfo.getApkContentsSigners() : o.signatures;
            if (a == null || a.length == 0 || b == null) return 6;
            return new java.util.HashSet<>(java.util.Arrays.asList(a)).equals(new java.util.HashSet<>(java.util.Arrays.asList(b))) ? 0 : 7;  /* (the installer checks it again, and for good) */
        } catch (Exception e) {
            android.util.Log.w("FFD", "update: " + e);
            return 8;
        }
    }

    /** How often in a row the game was opened again by itself (tests: FFD_TEST_REOPEN). */
    public int reopened() {
        return getIntent().getIntExtra("reopened", 0);
    }

    @Override
    protected void onPause() {
        // before super: anything held on the overlay is released while the native side still listens
        if (touchOverlay != null) touchOverlay.onPause();
        front = false;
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

    /** The selected button in the orange Android marks a focused one with, the others as they were. */
    private static void markSelected(Button[] row, int sel, int plain) {
        for (int i = 0; i < row.length; i++) {
            Drawable d = row[i].getBackground();
            if (d == null) continue;
            d = d.mutate();
            if (i == sel) d.setColorFilter(0xfff57c0a, PorterDuff.Mode.MULTIPLY);
            else if (plain != Color.TRANSPARENT) d.setColorFilter(plain, PorterDuff.Mode.MULTIPLY);
            else d.clearColorFilter();
            row[i].invalidate();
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
        final Button[] row = new Button[buttonTexts.length];
        LinearLayout buttons = new LinearLayout(this);
        buttons.setOrientation(LinearLayout.HORIZONTAL);
        buttons.setGravity(Gravity.CENTER);
        for (int i = 0; i < buttonTexts.length; ++i) {
            Button button = row[i] = new Button(this);
            button.setFocusable(false);  // the selection is ours (below)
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
        final long shown = android.os.SystemClock.uptimeMillis();
        /* the selected button, visible from the start (M 12-23): Android shows no focus while the last input was a touch, and a player with a gamepad could not see
         * which button A would press. The default one first; left / right move it. A finger taps the buttons as before */
        final int[] sel = {0};
        for (int i = 0; i < row.length; i++) if (row[i] == mapping.get(KeyEvent.KEYCODE_ENTER)) sel[0] = i;
        final int plain = buttonBackgroundColor;
        markSelected(row, sel[0], plain);
        dialog.setOnKeyListener(new Dialog.OnKeyListener() {
            private int padDown;

            @Override
            public boolean onKey(DialogInterface d, int keyCode, KeyEvent event) {
                if (keyCode == KeyEvent.KEYCODE_DPAD_LEFT || keyCode == KeyEvent.KEYCODE_DPAD_RIGHT) {
                    int to = sel[0] + (keyCode == KeyEvent.KEYCODE_DPAD_LEFT ? -1 : 1);
                    if (event.getAction() == KeyEvent.ACTION_DOWN && to >= 0 && to < row.length) markSelected(row, sel[0] = to, plain);
                    return true;
                }
                Button button = keyCode == KeyEvent.KEYCODE_ENTER && row.length > 0 ? row[sel[0]] : mapping.get(keyCode);
                if (keyCode == KeyEvent.KEYCODE_BUTTON_A || keyCode == KeyEvent.KEYCODE_BUTTON_B) {
                    /* a gamepad (M 12-22): A = the selected button, B = the cancel button. Only a press that began here, and not in the first moment: the player may be
                     * pressing A in the game when the box comes up */
                    if (event.getAction() == KeyEvent.ACTION_DOWN) {
                        if (event.getRepeatCount() == 0 && event.getEventTime() - shown > 700) padDown = keyCode;
                        return true;
                    }
                    if (event.getAction() != KeyEvent.ACTION_UP || padDown != keyCode) return true;
                    padDown = 0;
                    button = keyCode == KeyEvent.KEYCODE_BUTTON_B ? mapping.get(KeyEvent.KEYCODE_ESCAPE) : row.length > 0 ? row[sel[0]] : null;
                    if (button != null) button.performClick();
                    return true;
                }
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

    /* ---- Pixel mode import (W41, owner 12-16): the player's own FF Legends (2010) folder through the system folder picker (Storage Access
     * Framework, no permission). SDL has no folder dialog on Android, and the importer (src/host/pix2010.c) reads plain folders, so the files it
     * needs are copied into <data folder>/pix-src, imported from there and deleted again. Driven by
     * settings_ui.c's import thread: pixTreeStart, then pixTreeState until it is not 1, then the import, then pixTreeClean. ---- */
    private static final int PIX_REQ_ART = 0x5046;
    private static final int PIX_MAX_FILES = 20000, PIX_MAX_DEPTH = 12;
    private static final long PIX_MAX_FILE = 32L << 20, PIX_MAX_TOTAL = 512L << 20;
    private volatile int pixState;   /* 0 idle, 1 picking or copying, 2 ready, 3 cancelled, 4 failed (pixError) */
    private final java.util.concurrent.atomic.AtomicInteger pixCount = new java.util.concurrent.atomic.AtomicInteger();   /* files copied */
    private volatile int pixTotal;   /* files to copy, known once the folder is listed (0 until then) */
    private volatile String pixError = "";
    private volatile boolean pixStop;  /* the activity is going away */
    private java.io.File pixDir;
    private final java.util.concurrent.atomic.AtomicLong pixBytes = new java.util.concurrent.atomic.AtomicLong();
    /** A limit the player can do something about: its text is shown. Other errors may name internal paths: only logged. */
    private static final class PixLimit extends java.io.IOException {
        PixLimit(String s) { super(s); }
    }
    /** One file to copy. */
    private static final class PixFile {
        final android.net.Uri from; final java.io.File to;
        PixFile(android.net.Uri from, java.io.File to) { this.from = from; this.to = to; }
    }

    public void pixTreeStart(String dir) {
        pixDir = new java.io.File(dir);
        pixCount.set(0); pixTotal = 0; pixBytes.set(0); pixError = ""; pixStop = false;
        pixState = 1;
        runOnUiThread(new Runnable() { public void run() { pixPick(); } });
    }
    public int pixTreeState() { return pixState; }
    public int pixTreeCount() { return pixCount.get(); }
    public int pixTreeTotal() { return pixTotal; }
    public String pixTreeError() { return pixError; }
    public void pixTreeClean(String dir) { pixDelete(new java.io.File(dir)); pixState = 0; }

    private static void pixDelete(java.io.File f) {  /* our own copy only: the folder is always called pix-src */
        if (!f.getName().equals("pix-src")) return;
        java.util.ArrayDeque<java.io.File> todo = new java.util.ArrayDeque<>(), dirs = new java.util.ArrayDeque<>();
        todo.push(f);
        while (!todo.isEmpty()) {
            java.io.File d = todo.pop();
            java.io.File[] l = d.listFiles();
            dirs.push(d);
            if (l != null) for (java.io.File c : l) { if (c.isDirectory()) todo.push(c); else c.delete(); }
        }
        while (!dirs.isEmpty()) dirs.pop().delete();
    }

    private void pixPick() {
        try {
            startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), PIX_REQ_ART);
        } catch (RuntimeException e) {  /* no documents app on this device */
            pixError = "This device has no folder picker.";
            pixState = 4;
        }
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        if (requestCode == CU_REQ_DIR || requestCode == CU_REQ_ZIP) { cuResult(requestCode, resultCode, data); return; }
        if (requestCode != PIX_REQ_ART) { super.onActivityResult(requestCode, resultCode, data); return; }
        if (pixState != 1) return;
        final android.net.Uri tree = resultCode == RESULT_OK && data != null ? data.getData() : null;
        if (tree == null) { pixState = 3; return; }
        new Thread(new Runnable() { public void run() {
            try {
                pixDelete(pixDir);  /* leftovers of an import that was cut off */
                String id = android.provider.DocumentsContract.getTreeDocumentId(tree);
                String name = pixName(id.substring(Math.max(id.lastIndexOf('/'), id.lastIndexOf(':')) + 1));
                java.util.ArrayList<PixFile> todo = new java.util.ArrayList<>();
                pixCount.set(0); pixTotal = 0;
                pixListDir(tree, id, new java.io.File(new java.io.File(pixDir, "art"), name == null ? "folder" : name), name == null ? "" : "/" + name, 0, todo);
                pixTotal = todo.size();
                pixCopyAll(todo);
                pixState = 2;  /* nothing copied: the importer says that there is no chapter data */
            } catch (Exception e) {
                android.util.Log.w("FFD", "pixel import copy", e);
                pixError = e instanceof PixLimit ? "Could not copy the chosen folder: " + e.getMessage() : "Could not copy the chosen folder. Is the storage full?";
                pixState = 4;
            }
        } }, "pix-copy").start();
    }

    /** A display name that is safe as one path component, else null. */
    private static String pixName(String n) {
        if (n == null || n.isEmpty() || n.equals(".") || n.equals("..") || n.length() > 200 || n.indexOf('/') >= 0 || n.indexOf('\\') >= 0 || n.indexOf('\0') >= 0) return null;
        return n;
    }

    /** Lists what the importer reads (src/host/pix2010.c): the chapters' .sp / .jar / .jam. Other files are left alone.
     *  rel = the path so far ("/a/b"). Makes the folders too. */
    private void pixListDir(android.net.Uri tree, String docId, java.io.File out, String rel, int depth, java.util.List<PixFile> todo) throws java.io.IOException {
        if (depth > PIX_MAX_DEPTH) return;
        if (pixStop) throw new java.io.IOException("stopped");
        java.util.ArrayList<String[]> dirs = new java.util.ArrayList<>(), files = new java.util.ArrayList<>();
        String[] cols = {android.provider.DocumentsContract.Document.COLUMN_DOCUMENT_ID, android.provider.DocumentsContract.Document.COLUMN_DISPLAY_NAME,
                         android.provider.DocumentsContract.Document.COLUMN_MIME_TYPE, android.provider.DocumentsContract.Document.COLUMN_SIZE};
        try (android.database.Cursor c = getContentResolver().query(
                android.provider.DocumentsContract.buildChildDocumentsUriUsingTree(tree, docId), cols, null, null, null)) {
            while (c != null && c.moveToNext()) {
                String name = pixName(c.getString(1));
                if (name == null) continue;
                if (android.provider.DocumentsContract.Document.MIME_TYPE_DIR.equals(c.getString(2))) dirs.add(new String[] {c.getString(0), name});
                else if (c.isNull(3) || c.getLong(3) <= PIX_MAX_FILE) files.add(new String[] {c.getString(0), name});
            }
        }
        for (String[] f : files) {
            String n = f[1].toLowerCase(java.util.Locale.ROOT);
            if (!n.endsWith(".sp") && !n.endsWith(".jar") && !n.endsWith(".jam")) continue;
            if (todo.size() >= PIX_MAX_FILES) throw new PixLimit("the folder holds too many files; choose the download's own folder");
            if (!out.isDirectory() && !out.mkdirs()) throw new java.io.IOException("cannot create " + out);
            todo.add(new PixFile(android.provider.DocumentsContract.buildDocumentUriUsingTree(tree, f[0]), new java.io.File(out, f[1])));
        }
        for (String[] d : dirs) {
            pixListDir(tree, d[0], new java.io.File(out, d[1]), rel + "/" + d[1], depth + 1, todo);
        }
    }

    /** Four copies at a time: opening a document is a call to another process and most of the time per file. The first error ends all. */
    private void pixCopyAll(final java.util.List<PixFile> todo) throws java.io.IOException {
        final java.util.concurrent.atomic.AtomicInteger next = new java.util.concurrent.atomic.AtomicInteger();
        final java.util.concurrent.atomic.AtomicReference<Exception> bad = new java.util.concurrent.atomic.AtomicReference<>();
        Thread[] t = new Thread[4];
        for (int i = 0; i < t.length; i++) {
            t[i] = new Thread(new Runnable() { public void run() {
                for (int n; bad.get() == null && (n = next.getAndIncrement()) < todo.size(); ) {
                    try {
                        if (pixStop) throw new java.io.IOException("stopped");
                        pixCopyFile(todo.get(n).from, todo.get(n).to);
                        pixCount.incrementAndGet();
                    } catch (Exception e) { bad.compareAndSet(null, e); }
                }
            } }, "pix-copy-" + i);
            t[i].start();
        }
        for (Thread x : t) {
            while (x.isAlive()) try { x.join(); } catch (InterruptedException e) { bad.compareAndSet(null, e); }
        }
        if (bad.get() instanceof PixLimit) throw (PixLimit) bad.get();
        if (bad.get() != null) throw new java.io.IOException(bad.get().getMessage(), bad.get());
    }

    private void pixCopyFile(android.net.Uri from, java.io.File to) throws java.io.IOException {
        byte[] buf = new byte[1 << 16];
        long size = 0;
        try (java.io.InputStream in = getContentResolver().openInputStream(from); java.io.OutputStream o = new java.io.FileOutputStream(to)) {
            if (in == null) throw new java.io.IOException("cannot read " + to.getName());
            for (int n; (n = in.read(buf)) > 0; ) {
                size += n;
                if (size > PIX_MAX_FILE) throw new PixLimit(to.getName() + " is too large");
                if (pixBytes.addAndGet(n) > PIX_MAX_TOTAL) throw new PixLimit("the folder holds too much; choose the download's own folder");
                o.write(buf, 0, n);
            }
        }
    }

    /** A request for the pixel art download (src/host/net_android.c); only builds with an address or test hooks call it. */
    public NetFetch netFetch() { return new NetFetch(); }

    /* ---- Custom asset import (owner 12-18, docs/CUSTOM-ASSETS-PLAN.md; M 12-18): the player's own pictures and font, a folder or a .zip,
     * through the system picker (no permission). The importer (src/host/custom_assets.c) reads plain files, so a folder's PNG / CSV / TTF / OTF
     * files (not Masters/) are copied into <data folder>/cu-src/<folder>, a zip as one file; custom_import reads it there, then it is deleted.
     * Driven by src/host/custom_android.c: cuTreeStart, cuTreeState until it is not 1, cuTreePath, the import, cuTreeClean. ---- */
    private static final int CU_REQ_DIR = 0x4355, CU_REQ_ZIP = 0x4356;
    private static final int CU_MAX_FILES = 30000, CU_MAX_DEPTH = 12;
    private static final long CU_MAX_FILE = 64L << 20, CU_MAX_TOTAL = 2048L << 20;
    private volatile int cuState;   /* 0 idle, 1 choosing or copying, 2 ready (cuPath), 3 cancelled, 4 failed (cuError) */
    private final java.util.concurrent.atomic.AtomicInteger cuCount = new java.util.concurrent.atomic.AtomicInteger();
    private volatile int cuTotal;
    private volatile long cuZipSize;  /* while a .zip is copied: its size, if known */
    private volatile String cuError = "", cuPath = "";
    private volatile boolean cuStop;
    private java.io.File cuDir;
    private final java.util.concurrent.atomic.AtomicLong cuBytes = new java.util.concurrent.atomic.AtomicLong();

    public void cuTreeStart(String dir) {
        cuDir = new java.io.File(dir);
        cuCount.set(0); cuTotal = 0; cuBytes.set(0); cuError = ""; cuPath = ""; cuStop = false;
        cuState = 1;
        runOnUiThread(new Runnable() { public void run() { cuChoose(); } });
    }
    public int cuTreeState() { return cuState; }
    public int cuTreeCount() { return cuCount.get(); }
    public int cuTreeTotal() { return cuTotal; }
    public String cuTreeError() { return cuError; }
    public String cuTreePath() { return cuPath; }
    public void cuTreeClean(String dir) { cuDelete(new java.io.File(dir)); cuState = 0; }

    private static void cuDelete(java.io.File f) {  /* our own copy only: the folder is always called cu-src */
        if (!f.getName().equals("cu-src")) return;
        java.util.ArrayDeque<java.io.File> todo = new java.util.ArrayDeque<>(), dirs = new java.util.ArrayDeque<>();
        todo.push(f);
        while (!todo.isEmpty()) {
            java.io.File d = todo.pop();
            java.io.File[] l = d.listFiles();
            dirs.push(d);
            if (l != null) for (java.io.File c : l) { if (c.isDirectory()) todo.push(c); else c.delete(); }
        }
        while (!dirs.isEmpty()) dirs.pop().delete();
    }

    /** Folder or zip: a dialog a controller can drive (A = the focused button, B = Cancel), then the matching system picker. */
    private void cuChoose() {
        /* the one pixel assets import (owner 12-19): the words of the desktop page (pixassets.c) */
        AlertDialog.Builder b = new AlertDialog.Builder(this).setTitle("Use my own pixel art")
            .setMessage("Choose a folder or a .zip. It can hold pictures (PNG), fonts, or the game files of the first version for phones from 2010.").setCancelable(false);
        b.setPositiveButton("Folder", new DialogInterface.OnClickListener() { public void onClick(DialogInterface d, int w) { cuPick(CU_REQ_DIR); } });
        b.setNeutralButton("Zip file", new DialogInterface.OnClickListener() { public void onClick(DialogInterface d, int w) { cuPick(CU_REQ_ZIP); } });
        b.setNegativeButton("Cancel", new DialogInterface.OnClickListener() { public void onClick(DialogInterface d, int w) { cuState = 3; } });
        final AlertDialog d = b.create();
        final boolean[] down = {false};  /* the release of the A that opened the dialog must not press its first button */
        d.setOnKeyListener(new DialogInterface.OnKeyListener() {
            @Override
            public boolean onKey(DialogInterface unused, int code, KeyEvent e) {
                boolean a = code == KeyEvent.KEYCODE_BUTTON_A, back = code == KeyEvent.KEYCODE_BUTTON_B || code == KeyEvent.KEYCODE_BACK;
                if (!a && !back) return false;
                if (e.getAction() == KeyEvent.ACTION_DOWN) { down[0] = true; return true; }
                if (e.getAction() != KeyEvent.ACTION_UP || e.isCanceled() || !down[0]) return true;
                down[0] = false;
                Button hit = d.getButton(DialogInterface.BUTTON_NEGATIVE);
                if (a) for (int k : new int[] {DialogInterface.BUTTON_POSITIVE, DialogInterface.BUTTON_NEUTRAL, DialogInterface.BUTTON_NEGATIVE}) {
                    Button x = d.getButton(k);
                    if (x != null && x.isFocused()) hit = x;
                }
                if (hit != null) hit.performClick();
                return true;
            }
        });
        d.show();
        Button p = d.getButton(DialogInterface.BUTTON_POSITIVE);
        if (p != null) p.requestFocus();
    }

    private void cuPick(int req) {
        try {
            if (req == CU_REQ_DIR) startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), req);
            else {
                Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*");
                i.putExtra(Intent.EXTRA_MIME_TYPES, new String[] {"application/zip", "application/x-zip-compressed", "application/x-zip", "application/octet-stream"});
                startActivityForResult(i, req);
            }
        } catch (RuntimeException e) {  /* no documents app on this device */
            cuError = "This device has no file picker.";
            cuState = 4;
        }
    }

    private void cuResult(final int req, int resultCode, Intent data) {
        if (cuState != 1) return;
        final android.net.Uri uri = resultCode == RESULT_OK && data != null ? data.getData() : null;
        if (uri == null) { cuState = 3; return; }
        new Thread(new Runnable() { public void run() {
            try {
                cuDelete(cuDir);  /* leftovers of an import that was cut off */
                if (!cuDir.isDirectory() && !cuDir.mkdirs()) throw new java.io.IOException("cannot create " + cuDir);
                if (req == CU_REQ_ZIP) {
                    String name = null;
                    cuZipSize = 0;
                    try (android.database.Cursor c = getContentResolver().query(uri, new String[] {android.provider.OpenableColumns.DISPLAY_NAME, android.provider.OpenableColumns.SIZE}, null, null, null)) {
                        if (c != null && c.moveToFirst()) { name = pixName(c.getString(0)); if (!c.isNull(1)) cuZipSize = c.getLong(1); }
                    }
                    if (name == null || !name.toLowerCase(java.util.Locale.ROOT).endsWith(".zip")) name = "custom.zip";
                    java.io.File to = new java.io.File(cuDir, name);
                    cuTotal = 100;  /* one file: the count is its percentage */
                    cuCopyFile(uri, to, CU_MAX_TOTAL);
                    cuCount.set(100);
                    cuZipSize = 0;
                    cuPath = to.getPath();
                } else {
                    String id = android.provider.DocumentsContract.getTreeDocumentId(uri);
                    String name = pixName(id.substring(Math.max(id.lastIndexOf('/'), id.lastIndexOf(':')) + 1));
                    java.io.File out = new java.io.File(cuDir, name == null ? "folder" : name);
                    if (!out.isDirectory() && !out.mkdirs()) throw new java.io.IOException("cannot create " + out);
                    java.util.ArrayList<PixFile> todo = new java.util.ArrayList<>();
                    cuListDir(uri, id, out, 0, todo);
                    cuTotal = todo.size();
                    cuCopyAll(todo);
                    cuPath = out.getPath();
                }
                cuState = 2;
            } catch (Exception e) {
                android.util.Log.w("FFD", "custom import copy", e);
                cuError = e instanceof PixLimit ? "Could not copy what you chose: " + e.getMessage() : "Could not copy what you chose. Is the storage full?";
                cuState = 4;
            }
        } }, "cu-copy").start();
    }

    /** What the importer reads: PNG, CSV (Inventory.csv, Keep-originals.csv), TTF / OTF, and (owner 12-19, the one pixel assets import,
     *  src/host/pixassets.c) the i-mode downloads' .sp / .jar / .jam; Set.txt and the other .txt of a pack with several sets. Masters/ is never
     *  read. A folder with a Pack.txt is copied whole: the game compares it with that list (artflow.c). Makes the folders too. */
    private boolean cuWhole;
    private void cuListDir(android.net.Uri tree, String docId, java.io.File out, int depth, java.util.List<PixFile> todo) throws java.io.IOException {
        if (depth > CU_MAX_DEPTH) return;
        if (cuStop) throw new java.io.IOException("stopped");
        java.util.ArrayList<String[]> dirs = new java.util.ArrayList<>(), files = new java.util.ArrayList<>(), masters = new java.util.ArrayList<>();
        String[] cols = {android.provider.DocumentsContract.Document.COLUMN_DOCUMENT_ID, android.provider.DocumentsContract.Document.COLUMN_DISPLAY_NAME,
                         android.provider.DocumentsContract.Document.COLUMN_MIME_TYPE, android.provider.DocumentsContract.Document.COLUMN_SIZE};
        try (android.database.Cursor c = getContentResolver().query(
                android.provider.DocumentsContract.buildChildDocumentsUriUsingTree(tree, docId), cols, null, null, null)) {
            while (c != null && c.moveToNext()) {
                String name = pixName(c.getString(1));
                if (name == null) continue;
                if (android.provider.DocumentsContract.Document.MIME_TYPE_DIR.equals(c.getString(2))) {
                    (name.equalsIgnoreCase("Masters") ? masters : dirs).add(new String[] {c.getString(0), name});
                } else if (c.isNull(3) || c.getLong(3) <= CU_MAX_FILE) files.add(new String[] {c.getString(0), name});
            }
        }
        if (depth == 0) {
            cuWhole = false;
            for (String[] f : files) cuWhole |= f[1].equals("Pack.txt");
        }
        if (cuWhole) for (String[] m : masters) dirs.add(m);
        boolean made = out.isDirectory();
        for (String[] f : files) {
            String n = f[1].toLowerCase(java.util.Locale.ROOT);
            if (!cuWhole && !n.endsWith(".txt") && !(n.endsWith(".zip") && out.getName().equalsIgnoreCase("Sets")) && !n.endsWith(".png") && !n.endsWith(".csv") && !n.endsWith(".ttf") && !n.endsWith(".otf")
                && !n.endsWith(".sp") && !n.endsWith(".jar") && !n.endsWith(".jam")) continue;
            if (todo.size() >= CU_MAX_FILES) throw new PixLimit("the folder holds too many files; choose the set's own folder");
            if (!made && !(made = out.mkdirs())) throw new java.io.IOException("cannot create " + out);
            todo.add(new PixFile(android.provider.DocumentsContract.buildDocumentUriUsingTree(tree, f[0]), new java.io.File(out, f[1])));
        }
        for (String[] d : dirs) cuListDir(tree, d[0], new java.io.File(out, d[1]), depth + 1, todo);
    }

    private void cuCopyAll(final java.util.List<PixFile> todo) throws java.io.IOException {
        final java.util.concurrent.atomic.AtomicInteger next = new java.util.concurrent.atomic.AtomicInteger();
        final java.util.concurrent.atomic.AtomicReference<Exception> bad = new java.util.concurrent.atomic.AtomicReference<>();
        Thread[] t = new Thread[4];
        for (int i = 0; i < t.length; i++) {
            t[i] = new Thread(new Runnable() { public void run() {
                for (int n; bad.get() == null && (n = next.getAndIncrement()) < todo.size(); ) {
                    try {
                        if (cuStop) throw new java.io.IOException("stopped");
                        cuCopyFile(todo.get(n).from, todo.get(n).to, CU_MAX_FILE);
                        cuCount.incrementAndGet();
                    } catch (Exception e) { bad.compareAndSet(null, e); }
                }
            } }, "cu-copy-" + i);
            t[i].start();
        }
        for (Thread x : t) {
            while (x.isAlive()) try { x.join(); } catch (InterruptedException e) { bad.compareAndSet(null, e); }
        }
        if (bad.get() instanceof PixLimit) throw (PixLimit) bad.get();
        if (bad.get() != null) throw new java.io.IOException(bad.get().getMessage(), bad.get());
    }

    private void cuCopyFile(android.net.Uri from, java.io.File to, long max) throws java.io.IOException {
        byte[] buf = new byte[1 << 16];
        long size = 0;
        try (java.io.InputStream in = getContentResolver().openInputStream(from); java.io.OutputStream o = new java.io.FileOutputStream(to)) {
            if (in == null) throw new java.io.IOException("cannot read " + to.getName());
            for (int n; (n = in.read(buf)) > 0; ) {
                size += n;
                if (cuStop) throw new java.io.IOException("stopped");
                if (size > max) throw new PixLimit(to.getName() + " is too large");
                long all = cuBytes.addAndGet(n);
                if (all > CU_MAX_TOTAL) throw new PixLimit("it holds too much (more than 2 GB)");
                if (cuZipSize > 0) cuCount.set((int)Math.min(99, all * 100 / cuZipSize));
                o.write(buf, 0, n);
            }
        }
    }

    /** A system dialog a controller can drive too: A presses the focused button, B is the last one (or OK). */
    private void pixDialog(String title, String text, String yes, String no, final Runnable onYes, final Runnable onNo) {
        AlertDialog.Builder b = new AlertDialog.Builder(this).setTitle(title).setMessage(text).setCancelable(false);
        b.setPositiveButton(yes, new DialogInterface.OnClickListener() { public void onClick(DialogInterface d, int w) { if (onYes != null) onYes.run(); } });
        if (no != null) b.setNegativeButton(no, new DialogInterface.OnClickListener() { public void onClick(DialogInterface d, int w) { onNo.run(); } });
        final AlertDialog d = b.create();
        d.setOnKeyListener(new DialogInterface.OnKeyListener() {
            @Override
            public boolean onKey(DialogInterface unused, int code, KeyEvent e) {
                boolean a = code == KeyEvent.KEYCODE_BUTTON_A, back = code == KeyEvent.KEYCODE_BUTTON_B || code == KeyEvent.KEYCODE_BACK;
                if (!a && !back) return false;
                if (e.getAction() != KeyEvent.ACTION_UP || e.isCanceled()) return true;
                Button p = d.getButton(DialogInterface.BUTTON_POSITIVE), n = d.getButton(DialogInterface.BUTTON_NEGATIVE);
                boolean hasNo = n != null && n.getVisibility() == View.VISIBLE;
                Button hit = hasNo && (back || n.isFocused()) ? n : p;
                if (hit != null) hit.performClick();
                return true;
            }
        });
        d.show();
        Button p = d.getButton(DialogInterface.BUTTON_POSITIVE);
        if (p != null) p.requestFocus();
    }

    /** The import's report (one line per chapter, then the totals and the covered maps). */
    public void pixReport(final String title, final String text) {
        runOnUiThread(new Runnable() { public void run() { if (!isFinishing()) pixDialog(title, text, "OK", null, null, null); } });
    }

    /**
     * Export save (src/host/import.c export_save_file): SDL's save dialog starts the system "create document" screen without a file
     * name. Suggest one, so the user only has to tap Save. The other one: Save log file (src/host/poslog.c), a text file.
     * android_save_name (custom_android.c) gives another name for the next save screen, once.
     */
    private volatile String saveName;
    public void saveName(String name) { saveName = name; }
    @Override
    public void startActivityForResult(Intent intent, int requestCode) {
        if (intent != null && Intent.ACTION_CREATE_DOCUMENT.equals(intent.getAction()) && !intent.hasExtra(Intent.EXTRA_TITLE)) {
            String n = saveName;
            saveName = null;
            intent.putExtra(Intent.EXTRA_TITLE, n != null ? n : "text/plain".equals(intent.getType()) ? "ffd-log.txt" : "ffd-save.bin");
        }
        super.startActivityForResult(intent, requestCode);
    }

    /** Share a run's picture (src/host/shareout.c, on the game's thread): Android's share window. false: it could not be opened. */
    public boolean sharePicture(String path) {
        try {
            final Intent i = path == null ? null : SharedPicture.share(this, new java.io.File(path));
            if (i == null) return false;
            startActivity(i);
            return true;
        } catch (java.io.IOException | RuntimeException e) {
            android.util.Log.w("ffd", "share: " + e.getClass().getSimpleName());
            return false;
        }
    }
}
