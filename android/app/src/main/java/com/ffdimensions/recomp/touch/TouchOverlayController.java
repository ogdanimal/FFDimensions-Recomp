package com.ffdimensions.recomp.touch;

import android.app.Activity;
import android.os.Handler;
import android.os.Looper;
import android.view.Gravity;
import android.view.InputEvent;
import android.view.View;
import android.view.ViewGroup;
import android.widget.FrameLayout;

/**
 * Owns the on-screen controls for one activity: installs the view over SDL's
 * surface, keeps it in step with the game's menu state, and puts up the settings
 * and layout editor.
 *
 * <p>Kept separate from {@link TouchOverlayView} so the view stays a view — drawing
 * and touch only — with the activity, dialogs and the polling loop kept out of it.
 */
public final class TouchOverlayController {

    /**
     * How often to ask native code whether a menu is up. Fast enough that the pad is
     * gone before a thumb arrives at the menu it just opened, slow enough to be
     * invisible on a battery graph — this is one atomic read per tick.
     */
    private static final long MENU_POLL_MS = 120L;

    private final Activity activity;
    private final TouchOverlayView view;
    private final Handler handler = new Handler(Looper.getMainLooper());

    private boolean polling;

    /** SDL's layout, kept so the editor toolbar can be parented over the pad. */
    private ViewGroup host;

    private final Runnable menuPoll = new Runnable() {
        @Override
        public void run() {
            if (!polling) {
                return;
            }
            view.setMenuOpen(NativeTouch.isMenuOpen());
            view.setBattle(NativeTouch.battle());
            view.setMenuRow(NativeTouch.menuRow());
            view.setFastForwardLit(NativeTouch.isFastForward());
            view.setDpad(NativeTouch.isDpad());  // issue #7: Settings -> Controls -> Touch movement
            // The visibility mode is owned by the game's settings menu, so it is read
            // on the same tick rather than pushed: the player can change it while the
            // overlay is on screen, and this way the pad follows within a frame or two
            // with no callback to wire up and nothing to keep in sync.
            TouchLayout.Visibility mode = NativeTouch.mode();
            if (mode != null && mode != view.layout().visibility) {
                TouchLayout layout = view.layout();
                layout.visibility = mode;
                view.setLayout(layout);
            }
            int sensitivity = NativeTouch.stickSensitivity();
            if (sensitivity >= 0 && sensitivity != view.pad().stickSensitivity()) {
                view.pad().setStickSensitivity(sensitivity);
            }
            // FFD port: the size is a setting of the game's menu too (Settings -> Controls
            // -> Touch controls size), polled the same way as the mode.
            int size = NativeTouch.sizePercent();
            if (size > 0) {
                float scale = TouchLayout.clamp(size / 100f, TouchLayout.SCALE_MIN, TouchLayout.SCALE_MAX);
                if (Math.abs(scale - view.layout().globalScale) > 0.001f) {
                    TouchLayout layout = view.layout();
                    layout.globalScale = scale;
                    view.setLayout(layout);
                }
            }
            view.sendCovers();  // last: the size, the mode and the row are this tick's
            view.syncMapButton();
            handler.postDelayed(this, MENU_POLL_MS);
        }
    };

    /** Enter layout-edit mode. Called from the game's settings menu, off the UI thread. */
    public void requestEditorFromNative() {
        handler.post(() -> {
            if (host != null) {
                startEditing(host);
            }
        });
    }

    public TouchOverlayController(Activity activity) {
        this.activity = activity;
        this.view = new TouchOverlayView(activity);
        this.view.setLayout(TouchPrefs.load(activity));
        this.view.setOnLayoutChanged(this::persist);
    }

    public TouchOverlayView view() {
        return view;
    }

    /**
     * Add the overlay on top of an existing view hierarchy.
     *
     * <p>{@code parent} is SDL's own layout, which already holds its
     * {@code SurfaceView}. Adding afterwards puts this on top: the surface has no
     * {@code setZOrderOnTop}, so it composites below the window's ordinary views.
     */
    public void attachTo(ViewGroup parent) {
        host = parent;
        view.setOnSettingsRequested(() -> showSettings(parent));
        ViewGroup.LayoutParams lp = new ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.MATCH_PARENT);
        parent.addView(view, lp);
        // The surface below must keep receiving key events and SDL's own touches; the
        // overlay only ever consumes touches that land on a control.
        view.setFocusable(false);
    }

    /** Auto mode (owner 12-13): a gamepad connected while the app runs hides the pad, as using one does. */
    private final android.hardware.input.InputManager.InputDeviceListener padListener =
            new android.hardware.input.InputManager.InputDeviceListener() {
        @Override
        public void onInputDeviceAdded(int id) {
            android.view.InputDevice d = android.view.InputDevice.getDevice(id);
            if (d != null && !d.isVirtual()
                    && ((d.getSources() & android.view.InputDevice.SOURCE_GAMEPAD) == android.view.InputDevice.SOURCE_GAMEPAD
                     || (d.getSources() & android.view.InputDevice.SOURCE_JOYSTICK) == android.view.InputDevice.SOURCE_JOYSTICK)) {
                view.noteGamepadUsed();
            }
        }

        @Override
        public void onInputDeviceRemoved(int id) {}

        @Override
        public void onInputDeviceChanged(int id) {}
    };

    public void onResume() {
        try {
            ((android.hardware.input.InputManager) activity.getSystemService(android.content.Context.INPUT_SERVICE))
                    .registerInputDeviceListener(padListener, handler);
        } catch (RuntimeException ignored) {
            // no listener: Auto still hides at the first pad press
        }
        polling = true;
        handler.removeCallbacks(menuPoll);
        handler.post(menuPoll);
        NativeTouch.setActive(view.isPadShown());
    }

    public void onPause() {
        try {
            ((android.hardware.input.InputManager) activity.getSystemService(android.content.Context.INPUT_SERVICE))
                    .unregisterInputDeviceListener(padListener);
        } catch (RuntimeException ignored) {
            // not registered
        }
        polling = false;
        handler.removeCallbacks(menuPoll);
        // Anything held when the app went away would otherwise still be held when it
        // comes back — or worse, for the rest of the session.
        view.release();
        NativeTouch.setActive(false);
    }

    /** Feed a raw input event in so a physical pad can auto-hide the overlay. */
    public void noteInputEvent(InputEvent event) {
        if (TouchOverlayView.isGamepadEvent(event)) {
            view.noteGamepadUsed();
        }
    }

    private void persist() {
        TouchPrefs.save(activity, view.layout());
    }

    // ------------------------------------------------------------- editor / UI

    /**
     * Put the pad into edit mode with a small toolbar, so controls can be dragged
     * where a given pair of hands actually wants them.
     *
     * <p>The editor is the overlay itself rather than a separate mock screen. The
     * only question it has to answer is "can my thumb reach that", and a mock at a
     * different size, on a different aspect ratio, without the game behind it,
     * cannot answer that question.
     */
    public void startEditing(ViewGroup parent) {
        if (view.isEditing()) {
            return;
        }
        view.setEditing(true);

        final TouchControl[] all = TouchControl.values();
        final String[] names = new String[all.length + 1];
        for (int i = 0; i < all.length; i++) {
            names[i] = "Size of: " + label(all[i]);
        }
        names[all.length] = "Tap a button to size it";
        final EditorBar bar = new EditorBar(activity, "Drag to move", names);

        // Relabels as the selection changes, so the size buttons always say what they
        // are about to resize. Without it "-" and "+" are a guess.
        final Runnable relabel = () -> {
            TouchControl sel = view.selected();
            bar.words.say(sel == null ? names[all.length] : "Size of: " + label(sel));
            bar.smaller.setEnabled(sel != null);
            bar.bigger.setEnabled(sel != null);
        };
        relabel.run();
        bar.smaller.setOnClickListener(v -> {
            view.nudgeSelectedScale(-0.1f);
            relabel.run();
        });
        bar.bigger.setOnClickListener(v -> {
            view.nudgeSelectedScale(0.1f);
            relabel.run();
        });

        // The view reports selection changes through the same callback it uses for
        // moves, so touching a control updates the label too.
        // The bar is out of the way while something is dragged: it may lie where the control should go.
        view.setOnLayoutChanged(() -> {
            persist();
            relabel.run();
            bar.setVisibility(view.isDragging() ? View.INVISIBLE : View.VISIBLE);
        });
        bar.reset.setOnClickListener(v -> {
            view.setLayout(TouchLayout.defaults());
            persist();
        });

        FrameLayout.LayoutParams lp = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT,
                ViewGroup.LayoutParams.WRAP_CONTENT);
        // At the bottom, where the stock layout has nothing: at the top it lay on Sprint, the menu handle, Map, START and FF, and none of
        // them could be taken. The arrow takes the bar to the other side, for what the player has put under it.
        lp.gravity = Gravity.BOTTOM | Gravity.CENTER_HORIZONTAL;
        lp.topMargin = lp.bottomMargin = dp(10);
        bar.side.setOnClickListener(v -> {
            boolean down = (lp.gravity & Gravity.BOTTOM) == Gravity.BOTTOM;
            lp.gravity = (down ? Gravity.TOP : Gravity.BOTTOM) | Gravity.CENTER_HORIZONTAL;
            bar.side.shape(down ? EditorBar.Key.DOWN : EditorBar.Key.UP);
            bar.setLayoutParams(lp);
        });

        FrameLayout host = new FrameLayout(activity);
        host.addView(bar, lp);
        parent.addView(host, new ViewGroup.LayoutParams(  // (takes no touch beside the bar: those are the view's)
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.MATCH_PARENT));

        bar.done.setOnClickListener(v -> {
            view.setEditing(false);
            persist();
            view.setOnLayoutChanged(this::persist);
            parent.removeView(host);
        });
    }

    /** The settings sheet: how big, how visible, and whether it buzzes. */
    public void showSettings(ViewGroup editorParent) {
        final ViewGroup parent = editorParent != null ? editorParent : host;
        TouchLayout layout = view.layout();

        // No show/hide control here on purpose. That setting lives in the game's own
        // menu (Settings -> Controls -> Touch controls) and is stored in settings.ini, which this sheet cannot write. The mode poll rewrites
        // layout.visibility from that config every 120 ms, so a duplicate control here
        // would be undone within a frame or two while still being persisted to
        // SharedPreferences -- two stores disagreeing behind a control that looks like
        // it works.
        // FFD port: the size moved to the same menu, for the same reason.
        new OverlaySheet(activity, layout.opacity, TouchLayout.OPACITY_MIN, TouchLayout.OPACITY_MAX, value -> {
            layout.opacity = value;
            view.setLayout(layout);
            persist();
        }, layout.haptics, on -> {
            layout.haptics = on;
            persist();
        }, () -> {
            if (parent != null) {
                startEditing(parent);
            }
        }).show();
    }

    /** Human-readable name for the toolbar, since enum names are not player-facing. */
    private static String label(TouchControl control) {
        switch (control) {
            case STICK:   return "Stick";
            case START:   return "Start";
            case MENU:    return "Menu";
            case Y: case B: case A: case X:
                          return "A / B / X / Y";
            case RUN:     return "Sprint";
            case FF:      return "Fast-forward";
            case MAP:     return "Map";
            default:      return control.name();
        }
    }

    private int dp(int value) {
        return (int) (value * activity.getResources().getDisplayMetrics().density);
    }
}
