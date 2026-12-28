package com.ffdimensions.recomp.touch;

/**
 * The on-screen controls and what each one presses.
 *
 * <p>Every control emits an <em>SDL game controller</em> input, not an N64 button.
 * That indirection is the whole design: the overlay is merged into
 * SDL's gamepad events alongside physical pads (see
 * {@code src/host/touch_android.c}), so whatever the player has
 * bound in Settings &rarr; Controls is what the on-screen button does. Rebinding B
 * moves the on-screen B with it. Emitting game actions directly would instead have needed a second, parallel
 * binding system that could silently drift out of step with the real one.
 *
 * <p>FFD port: the N64 set (A, B, the C cluster, Z, L, R) became the set this game
 * reads: the stick, an A/B/X/Y diamond, L, R, Start and the settings handle.
 */
public enum TouchControl {

    /** Analog stick: the left stick (walks; moves the cursor in menus). Issue #7: or a d-pad in the same place (TouchPad.setDpad). */
    STICK(Kind.STICK, "", Dir.NONE, Sdl.NONE, Sdl.NONE),

    /*
     * FFD (port): the face buttons, an Xbox-style diamond -- Y top, B right, A bottom,
     * X left -- in place of the N64 C cluster. Y is the diamond's anchor; the other
     * three are placed from it (TouchLayout.geometry), so the diamond moves as one.
     * A = OK, B = back, X / Y as the game's prompts say; the remap in Settings ->
     * Controls applies to them as to a real pad.
     */
    Y(Kind.BUTTON, "Y", Dir.NONE, Sdl.BUTTON_NORTH, Sdl.NONE),
    B(Kind.BUTTON, "B", Dir.NONE, Sdl.BUTTON_EAST, Sdl.NONE),
    A(Kind.BUTTON, "A", Dir.NONE, Sdl.BUTTON_SOUTH, Sdl.NONE),
    X(Kind.BUTTON, "X", Dir.NONE, Sdl.BUTTON_WEST, Sdl.NONE),

    /** Shoulders: L, and R (the world map). */
    L(Kind.SHOULDER, "L", Dir.NONE, Sdl.BUTTON_LEFTSHOULDER, Sdl.NONE),
    R(Kind.SHOULDER, "R", Dir.NONE, Sdl.BUTTON_RIGHTSHOULDER, Sdl.NONE),

    /*
     * The triggers, beside L and R (owner 12-13), labelled by what they do: the left trigger runs while held, the right one
     * fast-forwards while held. Analog triggers driven to full while held, so the remap (Settings -> Controls) applies to them.
     */
    RUN(Kind.SHOULDER, "Sprint", Dir.NONE, Sdl.NONE, Sdl.AXIS_TRIGGERLEFT),
    FF(Kind.SHOULDER, "FF", Dir.NONE, Sdl.NONE, Sdl.AXIS_TRIGGERRIGHT),

    START(Kind.BUTTON, "START", Dir.NONE, Sdl.BUTTON_START, Sdl.NONE),

    /**
     * Opens this app's settings (F1) -- the on-screen stand-in for Select / Back.
     * Without it, a device with no gamepad could reach Settings only with the
     * two-finger hold.
     */
    MENU(Kind.MENU, "", Dir.NONE, Sdl.BUTTON_BACK, Sdl.NONE),

    /**
     * "Map" (src/host/mapbtn.c), on the pad only while the game has a map to show; it sends no button, the game gets a call. Without the pad the
     * game draws a button of its own, in its blue look, at the place the player gave this one.
     */
    MAP(Kind.SHOULDER, "Map", Dir.NONE, Sdl.NONE, Sdl.NONE);

    /**
     * SDL input ids, mirrored from {@code SDL_gamecontroller.h}.
     *
     * <p>These live in a nested class for two reasons. Java forbids an enum
     * constant's arguments from referring to a static field of the same enum by
     * simple name (the fields initialise after the constants), so they could not
     * be plain fields here. And {@code src/host/touch_android.c} static-asserts
     * every value below against the real SDL enum, so an SDL renumbering breaks
     * the native build and names this file — instead of shipping an overlay where
     * every button silently presses the wrong thing.
     */
    public static final class Sdl {
        private Sdl() {}

        public static final int NONE = -1;

        // SDL_GamepadButton (SDL3; the same numbers as SDL2's SDL_GameControllerButton)
        public static final int BUTTON_SOUTH = 0;
        public static final int BUTTON_EAST = 1;
        public static final int BUTTON_WEST = 2;
        public static final int BUTTON_NORTH = 3;
        public static final int BUTTON_BACK = 4;
        public static final int BUTTON_START = 6;
        public static final int BUTTON_LEFTSHOULDER = 9;
        public static final int BUTTON_RIGHTSHOULDER = 10;
        // issue #7: the on-screen d-pad (the stick's place when Touch movement = D-pad)
        public static final int BUTTON_DPAD_UP = 11;
        public static final int BUTTON_DPAD_DOWN = 12;
        public static final int BUTTON_DPAD_LEFT = 13;
        public static final int BUTTON_DPAD_RIGHT = 14;

        // SDL_GameControllerAxis
        public static final int AXIS_LEFTX = 0;
        public static final int AXIS_LEFTY = 1;
        public static final int AXIS_TRIGGERLEFT = 4;
        public static final int AXIS_TRIGGERRIGHT = 5;

        /** Length of the axis array the native side expects. */
        public static final int AXIS_COUNT = 6;
    }

    /** How a control is drawn and hit-tested. */
    public enum Kind {
        /** Round button, one circular hit target. */
        BUTTON,
        /** Rounded rectangle along a screen edge — L, R, Run, FF and Map. */
        SHOULDER,
        /** Analog stick: a base ring with a knob that follows the finger. */
        STICK,
        /** The settings handle: drawn as a hamburger rather than a glyph. */
        MENU
    }

    /** Which way a control's arrow points, for the C cluster. */
    public enum Dir { NONE, UP, RIGHT, DOWN, LEFT }

    public final Kind kind;
    public final String label;
    public final Dir dir;
    /** SDL button this control presses, or {@link Sdl#NONE} if it drives an axis. */
    public final int sdlButton;
    /** SDL axis this control drives to 1.0, or {@link Sdl#NONE} if it is a button. */
    public final int sdlAxis;

    TouchControl(Kind kind, String label, Dir dir, int sdlButton, int sdlAxis) {
        this.kind = kind;
        this.label = label;
        this.dir = dir;
        this.sdlButton = sdlButton;
        this.sdlAxis = sdlAxis;
    }

    /** True if this control is one of the four face buttons (FFD port; was the C cluster). */
    public boolean isFace() {
        return this == Y || this == B || this == A || this == X;
    }

    /** The face diamond in order: up, right, down, left. */
    public static final TouchControl[] FACE = { Y, B, A, X };
}
