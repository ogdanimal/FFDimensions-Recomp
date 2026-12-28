package com.ffdimensions.recomp.touch;

/**
 * The one seam between the on-screen controls and the game.
 *
 * <p>A few calls, none of them blocking: the overlay pushes
 * the whole virtual pad every time it changes, and native code reads it from the
 * game thread. See {@code src/host/touch_android.c} for what happens on the far side
 * (FFD port: each change becomes SDL gamepad events, so both engines read it like a pad).
 *
 * <h2>Why every call is guarded</h2>
 * {@code libmain.so} is loaded by {@code SDLActivity} before the overlay exists, so in
 * the app these calls always resolve. The view does not assume that, though: the first
 * call latches whether the symbols are actually there, and every call after that is a
 * field test, so hosting the overlay in a process without the library degrades to a
 * pad that sends nothing rather than an UnsatisfiedLinkError. Nothing here throws.
 */
public final class NativeTouch {

    private NativeTouch() {}

    /**
     * Tri-state: unknown until the first call, then permanently available or not.
     * Never reset — a process either has the game's native library or it does not.
     */
    private static Boolean available;

    private static boolean available() {
        if (available == null) {
            try {
                // A no-op probe: clearing state that is already clear is harmless, and
                // it is the cheapest way to find out whether the symbols resolved.
                nativeClearState();
                available = Boolean.TRUE;
            } catch (UnsatisfiedLinkError e) {
                available = Boolean.FALSE;
            }
        }
        return available;
    }

    /**
     * Push the complete virtual pad state.
     *
     * @param buttonMask bit {@code n} set means SDL button {@code n} is held
     * @param axes       indexed by SDL axis; length may be short, the rest read neutral
     */
    public static void setState(int buttonMask, float[] axes) {
        if (!available()) {
            return;
        }
        try {
            nativeSetState(buttonMask, axes);
        } catch (UnsatisfiedLinkError ignored) {
            available = Boolean.FALSE;
        }
    }

    /**
     * Tell native code whether the overlay is currently driving input. Passing
     * {@code false} also drops the pad to neutral, so a button held at the instant
     * the overlay was hidden cannot stay held.
     */
    public static void setActive(boolean active) {
        if (!available()) {
            return;
        }
        try {
            nativeSetActive(active);
        } catch (UnsatisfiedLinkError ignored) {
            available = Boolean.FALSE;
        }
    }

    /**
     * Whether a native menu is capturing input, so the overlay can hide and let its
     * touches through to the menu underneath. Returns false if the native library is
     * not loaded.
     */
    /**
     * What the overlay leaves out in the touch look, where the game's own command / target column sits under A/B/X/Y (BACKLOG #14, owner
     * 12-24): 0 nothing, 1 the title, 2 a battle, 3 a battle with a list open under the stick. 0 when the native library is not loaded (or
     * is an older one without the call). See {@link TouchPad#setBattle}.
     */
    public static int battle() {
        if (!available()) {
            return 0;
        }
        try {
            return nativeGetBattle();
        } catch (UnsatisfiedLinkError ignored) {
            return 0;
        }
    }

    /** "Buttons in menus" (0.9.2): what to do with A / B / X / Y while a menu page is up ({@link TouchPad#setMenuRow}); 0 with an older library. */
    public static int menuRow() {
        if (!available()) {
            return 0;
        }
        try {
            return nativeGetMenuRow();
        } catch (UnsatisfiedLinkError ignored) {
            return 0;
        }
    }

    /** Where the row of buttons under a menu page begins, 0..1 of the surface's width (0 = no row). */
    public static void setMenuRowLeft(float left) {
        if (!available()) {
            return;
        }
        try {
            nativeSetMenuRowLeft(left);
        } catch (UnsatisfiedLinkError ignored) {
            // an older library: its prompt line stays where it is
        }
    }

    /** What the drawn controls cover: left, top, right, bottom of each, 0..1 of the surface; at most 16 boxes, empty when none is drawn. */
    public static void setCovers(float[] boxes) {
        if (!available()) {
            return;
        }
        try {
            nativeSetCovers(boxes);
        } catch (UnsatisfiedLinkError ignored) {
            // an older library: its mini map stays where it is
        }
    }

    /** The Map button: {moved by the player, centre x, centre y (0..1 of the surface), its own size, the editor is open, the pad is up and draws it}. */
    public static void setMapButton(float[] state) {
        if (!available()) {
            return;
        }
        try {
            nativeSetMapButton(state);
        } catch (UnsatisfiedLinkError ignored) {
            // an older library: it has no such button
        }
    }

    /** Is there a map to show where the party is? Then the pad has its Map button. */
    public static boolean mapHere() {
        if (!available()) {
            return false;
        }
        try {
            return nativeMapHere();
        } catch (UnsatisfiedLinkError ignored) {
            return false;
        }
    }

    /** The pad's Map button was pressed. */
    public static void tapMap() {
        if (!available()) {
            return;
        }
        try {
            nativeTapMap();
        } catch (UnsatisfiedLinkError ignored) {
            // an older library: it has no such button
        }
    }

    /** The upper or lower colour of the game's windows, in the player's Menu colour; {@code other} when it is not known. */
    public static int windowColour(boolean bottom, int other) {
        if (!available()) {
            return other;
        }
        try {
            int c = nativeWindowColour(bottom);
            return c != 0 ? c : other;
        } catch (UnsatisfiedLinkError ignored) {
            return other;
        }
    }

    /** Whether one of the game's own buttons (Back, the member's name, the target list's small ones; the name entry page's) is at x, y (0..1 of the surface) in the touch look. */
    public static boolean overGameButton(float x, float y) {
        if (!available()) {
            return false;
        }
        try {
            return nativeOverGameButton(x, y);
        } catch (UnsatisfiedLinkError ignored) {
            return false;
        }
    }

    /** Whether this on-screen button does nothing on the game's page (X in the controller look's main menu). */
    public static boolean pageIgnores(int sdlButton) {
        if (!available()) {
            return false;
        }
        try {
            return nativePageIgnores(sdlButton);
        } catch (UnsatisfiedLinkError ignored) {
            return false;
        }
    }

    public static boolean isMenuOpen() {
        if (!available()) {
            return false;
        }
        try {
            return nativeIsMenuOpen();
        } catch (UnsatisfiedLinkError ignored) {
            available = Boolean.FALSE;
            return false;
        }
    }

    /**
     * Ask the game to open (or close) its config menu, as the settings handle.
     *
     * <p>Not routed through the virtual pad: the menu toggle is event-driven on the
     * native side, so a bit in the polled button mask is never seen by it. See
     * {@code hybridheaven::touch::request_menu_toggle}.
     */
    public static void requestMenuToggle() {
        if (!available()) {
            return;
        }
        try {
            nativeRequestMenuToggle();
        } catch (UnsatisfiedLinkError ignored) {
            available = Boolean.FALSE;
        }
    }

    /**
     * Visibility mode chosen in the game's own settings menu, or {@code null} when the
     * native library is absent, in which case the locally stored layout value stands in.
     *
     * <p>The game config owns this rather than SharedPreferences so there is exactly
     * one source of truth: the player changes it in the menu they already have open,
     * and it is saved with the rest of their settings.
     */
    public static TouchLayout.Visibility mode() {
        if (!available()) {
            return null;
        }
        try {
            switch (nativeGetMode()) {
                case 1:  return TouchLayout.Visibility.ALWAYS;
                case 2:  return TouchLayout.Visibility.NEVER;
                default: return TouchLayout.Visibility.AUTO;
            }
        } catch (UnsatisfiedLinkError ignored) {
            available = Boolean.FALSE;
            return null;
        }
    }

    /**
     * Stick response from the game config, 0..100, or -1 when the native library is
     * absent, in which case the pad keeps its current setting.
     */
    public static int stickSensitivity() {
        if (!available()) {
            return -1;
        }
        try {
            return nativeGetStickSensitivity();
        } catch (UnsatisfiedLinkError ignored) {
            available = Boolean.FALSE;
            return -1;
        }
    }

    /** FFD port: Settings -> Controls -> Touch controls size, in percent; -1 if unavailable. */
    public static int sizePercent() {
        if (!available()) {
            return -1;
        }
        try {
            return nativeGetSize();
        } catch (UnsatisfiedLinkError ignored) {
            available = Boolean.FALSE;
            return -1;
        }
    }

    /** Issue #7: Settings -> Controls -> Touch movement is D-pad (the stick's place shows a d-pad). */
    public static boolean isDpad() {
        if (!available()) {
            return false;
        }
        try {
            return nativeIsDpad();
        } catch (UnsatisfiedLinkError ignored) {
            available = Boolean.FALSE;
            return false;
        }
    }

    /** FFD (owner 12-13): fast-forward is on, so the FF button is drawn lit (toggle mode too). */
    public static boolean isFastForward() {
        if (!available()) {
            return false;
        }
        try {
            return nativeIsFastForward();
        } catch (UnsatisfiedLinkError ignored) {
            available = Boolean.FALSE;
            return false;
        }
    }

    private static native boolean nativeIsFastForward();
    private static native boolean nativeIsDpad();
    private static native int nativeGetSize();
    private static native void nativeSetState(int buttonMask, float[] axes);

    private static native int nativeGetStickSensitivity();

    private static native int nativeGetMode();

    private static native void nativeRequestMenuToggle();

    private static native boolean nativeIsMenuOpen();
    private static native int nativeGetBattle();
    private static native int nativeGetMenuRow();
    private static native void nativeSetMenuRowLeft(float left);

    private static native void nativeSetCovers(float[] boxes);
    private static native int nativeWindowColour(boolean bottom);
    private static native void nativeSetMapButton(float[] state);
    private static native boolean nativeMapHere();
    private static native void nativeTapMap();
    private static native boolean nativeOverGameButton(float x, float y);
    private static native boolean nativePageIgnores(int sdlButton);

    private static native void nativeSetActive(boolean active);

    private static native void nativeClearState();
}
