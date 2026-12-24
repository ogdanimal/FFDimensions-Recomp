package com.ffdimensions.recomp;

import android.app.Activity;
import android.app.ActivityOptions;
import android.app.AlertDialog;
import android.content.Intent;
import android.graphics.Color;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Process;
import android.util.Log;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;

import java.io.File;
import java.io.FileInputStream;

/**
 * The black page between closing the game and opening it again (FfdActivity.reopen; Dimensional Rifts, docs/orch/RIFTS-REOPEN-M.md). It runs in a
 * process of its own (":reopen"): it ends the game's process, waits until it is gone, starts the game and ends itself. The native code of both
 * engines needs a fresh process, and this page keeps a window of the app in front all the time: Android lets it start the game without
 * a notification, and the home screen does not show.
 */
public class ReopenActivity extends Activity {
    static final String PID = "pid", RUN = "run", AT = "at";
    private static final String TAG = "FFD";
    private final Handler handler = new Handler();
    private int pid, waited;
    private boolean started, asked;

    @Override
    protected void onCreate(Bundle b) {
        super.onCreate(b);
        View v = new View(this);
        v.setBackgroundColor(Color.BLACK);
        setContentView(v);
        hideBars();
        pid = getIntent().getIntExtra(PID, 0);
        /* made again by the system, or left behind when the player went away in that very moment: long over, and a game may be running */
        if (b != null || Math.abs(android.os.SystemClock.elapsedRealtime() - getIntent().getLongExtra(AT, 0)) > 10000) { end(); return; }
        handler.post(this::endGame);
    }

    private void hideBars() {
        if (Build.VERSION.SDK_INT >= 30) {
            WindowInsetsController c = getWindow().getInsetsController();
            if (c != null) {
                c.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
                c.hide(WindowInsets.Type.systemBars());
            }
        } else {
            getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
        }
    }

    /** The process pid is the game's: its name is the package's own. */
    private boolean gameRuns() {
        if (pid <= 0 || pid == Process.myPid() || !new File("/proc/" + pid).exists()) return false;
        byte[] b = new byte[256];
        try (FileInputStream f = new FileInputStream("/proc/" + pid + "/cmdline")) {
            int n = f.read(b), k = 0;
            while (k < n && b[k] != 0) k++;
            return new String(b, 0, k).equals(getPackageName());
        } catch (java.io.IOException e) {
            return false;
        }
    }

    private void endGame() {
        if (gameRuns()) {
            if (waited == 0) Process.killProcess(pid);
            waited += 20;
            if (waited < 3000) { handler.postDelayed(this::endGame, 20); return; }
            say();
            return;
        }
        Log.i(TAG, "reopen: the game's process is gone after " + waited + " ms");
        try {
            started = true;
            startActivity(new Intent(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_LAUNCHER).setClass(this, FfdActivity.class)
                    .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK | Intent.FLAG_ACTIVITY_NO_ANIMATION).putExtra("reopened", getIntent().getIntExtra("reopened", 0)),
                    ActivityOptions.makeCustomAnimation(this, 0, 0).toBundle());
            handler.postDelayed(this::say, 5000);  /* onStop comes first when the game is in front */
        } catch (RuntimeException e) {
            Log.w(TAG, "reopen: " + e);
            say();
        }
    }

    private void say() {
        if (asked || isFinishing()) return;
        asked = true;
        Log.w(TAG, "reopen: the game did not come up");
        new AlertDialog.Builder(this).setTitle(getApplicationInfo().loadLabel(getPackageManager())).setCancelable(false)
                .setMessage(getIntent().getBooleanExtra(RUN, false) ? "Please open the game again. It starts in your run."
                                                                   : "Please open the game again. It starts in your normal game.")
                .setPositiveButton("OK", (d, w) -> end()).show();
    }

    private void end() {
        handler.removeCallbacksAndMessages(null);
        finishAndRemoveTask();
    }

    /** The game is in front (or the player went to another app: then the next start plays what was chosen). */
    @Override
    protected void onStop() {
        super.onStop();
        if (started && !asked) end();
    }

    @Override
    protected void onDestroy() {
        super.onDestroy();
        System.exit(0);  /* nothing of this process is needed again; the next time it is a new one */
    }
}
