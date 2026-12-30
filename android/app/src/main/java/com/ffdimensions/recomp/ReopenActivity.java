package com.ffdimensions.recomp;

import android.app.Activity;
import android.app.ActivityOptions;
import android.app.AlertDialog;
import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.PackageInstaller;
import android.graphics.Color;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Process;
import android.provider.Settings;
import android.util.Log;
import android.view.Gravity;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.View;
import android.widget.TextView;

import java.io.File;
import java.io.FileInputStream;
import java.io.InputStream;
import java.io.OutputStream;

/**
 * The black page between closing the game and opening it again (FfdActivity.reopen; Dimensional Rifts, docs/orch/RIFTS-REOPEN-M.md). It runs in a
 * process of its own (":reopen"): it ends the game's process, waits until it is gone, starts the game and ends itself. The native code of both
 * engines needs a fresh process, and this page keeps a window of the app in front all the time: Android lets it start the game without
 * a notification, and the home screen does not show.
 *
 * With an APK (src/host/update_android.c) it hands that to Android's installer once the game's process is gone: the player's "Install unknown apps", then
 * the system's own question. Installed: Android ends every process of the app, this one too, and the player opens the game again (no app may open a window
 * by itself then). Not installed, whatever the reason: the game opens again as it was, and says so.
 */
public class ReopenActivity extends Activity {
    static final String PID = "pid", RUN = "run", AT = "at", APK = "apk";
    private static final String TAG = "FFD";
    private final Handler handler = new Handler();
    private int pid, waited;
    private boolean started, asked;
    private String apk;            /* the update; null = only open the game again */
    private boolean allowAsked;    /* the settings page "Install unknown apps" was shown */
    private boolean atSettings;
    private BroadcastReceiver answer;
    private TextView text;

    @Override
    protected void onCreate(Bundle b) {
        super.onCreate(b);
        text = new TextView(this);
        text.setBackgroundColor(Color.BLACK);
        text.setTextColor(Color.WHITE);
        text.setTextSize(20);
        text.setGravity(Gravity.CENTER);
        setContentView(text);
        hideBars();
        pid = getIntent().getIntExtra(PID, 0);
        apk = getIntent().getStringExtra(APK);
        /* Android 11 and later may end this process when the player allows the installing, and make the page again: then go on */
        if (b != null && apk != null && b.getBoolean("allowAsked") && new File(apk).isFile()) {
            allowAsked = atSettings = true;
            return;
        }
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

    /** A game that is not the one we ended: the player opened it meanwhile. It goes on, this page is over. */
    private boolean anotherGameRuns() {
        android.app.ActivityManager m = (android.app.ActivityManager)getSystemService(ACTIVITY_SERVICE);
        java.util.List<android.app.ActivityManager.RunningAppProcessInfo> l = m == null ? null : m.getRunningAppProcesses();  /* (only this app's own) */
        if (l != null) for (android.app.ActivityManager.RunningAppProcessInfo i : l) if (i.pid != Process.myPid() && i.pid != pid && getPackageName().equals(i.processName)) return true;
        return false;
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
        if (apk != null) install(); else openGame();
    }

    private void openGame() {
        text.setText("");
        try {
            started = true;
            startActivity(FfdActivity.passOn(new Intent(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_LAUNCHER).setClass(this, FfdActivity.class)
                    .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK | Intent.FLAG_ACTIVITY_NO_ANIMATION).putExtra("reopened", getIntent().getIntExtra("reopened", 0)), getIntent().hasExtra(FfdActivity.LAUNCHER)),
                    ActivityOptions.makeCustomAnimation(this, 0, 0).toBundle());
            handler.postDelayed(this::say, 5000);  /* onStop comes first when the game is in front */
        } catch (RuntimeException e) {
            Log.w(TAG, "reopen: " + e);
            say();
        }
    }

    @Override
    protected void onSaveInstanceState(Bundle b) {
        super.onSaveInstanceState(b);
        b.putBoolean("allowAsked", atSettings);  /* (only while the player is on that page: later the installer has it) */
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (atSettings) { atSettings = false; handler.post(this::install); }  /* back from "Install unknown apps" */
    }

    /** Android won't install it, or the player said no: the game as it was. src/host/update_android.c sees it at the start. */
    private void notInstalled(String why) {
        Log.w(TAG, "update: not installed: " + why);
        apk = null;
        if (isFinishing()) return;
        if (anotherGameRuns()) end(); else openGame();
    }

    private void install() {
        if (anotherGameRuns()) { Log.i(TAG, "update: a game runs, nothing is installed"); end(); return; }
        if (!new File(apk).isFile()) { notInstalled("no package"); return; }  /* (update_android.c: no copy of the saves, no update) */
        if (!getPackageManager().canRequestPackageInstalls()) {
            if (allowAsked) { notInstalled("not allowed"); return; }
            allowAsked = true;
            new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert).setTitle(getApplicationInfo().loadLabel(getPackageManager())).setCancelable(false)
                    .setMessage("Android wants to know if this app may install its update.\n\n\u2022 On the next page, switch it on.\n\u2022 Then go back.")
                    .setNegativeButton("Not now", (d, w) -> notInstalled("not now"))
                    .setPositiveButton("OK", (d, w) -> {
                        try {
                            startActivity(new Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES, Uri.parse("package:" + getPackageName())));
                            atSettings = true;
                        } catch (RuntimeException e) {
                            notInstalled(e.toString());
                        }
                    }).show();
            return;
        }
        text.setText("Installing the update.\n\nThen this closes. Please open the game again.");
        final String action = getPackageName() + ".UPDATE." + java.util.UUID.randomUUID();  /* before Android 13 any app can send to it: none can guess it */
        answer = new BroadcastReceiver() {
            @Override public void onReceive(Context c, Intent i) { answered(i); }
        };
        if (Build.VERSION.SDK_INT >= 33) registerReceiver(answer, new IntentFilter(action), Context.RECEIVER_NOT_EXPORTED);
        else registerReceiver(answer, new IntentFilter(action));
        final File f = new File(apk);
        new Thread(() -> {
            PackageInstaller pi = getPackageManager().getPackageInstaller();
            int id = -1;
            try {
                for (PackageInstaller.SessionInfo s : pi.getMySessions()) pi.abandonSession(s.getSessionId());  /* one that was broken off */
                PackageInstaller.SessionParams p = new PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL);
                p.setAppPackageName(getPackageName());
                p.setSize(f.length());
                if (Build.VERSION.SDK_INT >= 31) p.setRequireUserAction(PackageInstaller.SessionParams.USER_ACTION_NOT_REQUIRED);  /* it may still ask */
                if (org.libsdl.app.BuildConfig.DEBUG && Build.VERSION.SDK_INT >= 31 && new File(getFilesDir(), "test-ask").exists()) p.setRequireUserAction(PackageInstaller.SessionParams.USER_ACTION_REQUIRED);  /* TEST, gone in a release (check-release-apk.sh looks): as on Android 10 and 11, where it always asks */
                id = pi.createSession(p);
                try (PackageInstaller.Session s = pi.openSession(id)) {
                    try (InputStream in = new FileInputStream(f); OutputStream out = s.openWrite("base.apk", 0, f.length())) {
                        byte[] b = new byte[1 << 16];
                        for (int n; (n = in.read(b)) > 0;) out.write(b, 0, n);
                        s.fsync(out);
                    }
                    /* mutable: the installer writes its answer into it; only for this package */
                    s.commit(PendingIntent.getBroadcast(this, id, new Intent(action).setPackage(getPackageName()),
                            PendingIntent.FLAG_UPDATE_CURRENT | (Build.VERSION.SDK_INT >= 31 ? PendingIntent.FLAG_MUTABLE : 0)).getIntentSender());
                }
            } catch (java.io.IOException | RuntimeException e) {
                if (id >= 0) try { pi.abandonSession(id); } catch (RuntimeException x) { /* it is gone */ }
                handler.post(() -> notInstalled(e.toString()));
            }
        }, "update").start();
    }

    @SuppressWarnings("deprecation")
    private void answered(Intent i) {
        int st = i.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE);
        Log.i(TAG, "update: the installer says " + st + " " + i.getStringExtra(PackageInstaller.EXTRA_STATUS_MESSAGE));
        if (st == PackageInstaller.STATUS_PENDING_USER_ACTION) {
            Intent ask = i.getParcelableExtra(Intent.EXTRA_INTENT);
            try {
                if (ask == null) throw new IllegalStateException("no question");
                startActivity(ask);
            } catch (RuntimeException e) {
                notInstalled(e.toString());
            }
        } else if (st != PackageInstaller.STATUS_SUCCESS) notInstalled("status " + st);
        /* (success: Android ends us, mostly before it could say so) */
    }

    private void say() {
        if (asked || isFinishing()) return;
        asked = true;
        Log.w(TAG, "reopen: the game did not come up");
        new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert).setTitle(getApplicationInfo().loadLabel(getPackageManager())).setCancelable(false)
                .setMessage(getIntent().getBooleanExtra(RUN, false) ? "Please open the game again. It starts in your run."
                                                                   : "Please open the game again. It starts in your normal game.")
                .setPositiveButton("OK", (d, w) -> end()).show();
    }

    private void end() {
        handler.removeCallbacksAndMessages(null);
        if (answer != null) { unregisterReceiver(answer); answer = null; }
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
