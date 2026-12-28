package com.ffdimensions.recomp.touch;

import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/**
 * Turns finger positions into a virtual gamepad state.
 *
 * <p>The whole class is plain Java — no {@code MotionEvent}, no {@code Canvas} — so
 * the input logic stays separate from Android's event and drawing types.
 * {@link TouchOverlayView} does nothing but unpack Android events into the four
 * methods below and hand the result to JNI.
 *
 * <h2>State, not edges</h2>
 * Each event recomputes the entire button mask from the set of live pointers,
 * rather than incrementing and decrementing a per-button hold count. Both approaches
 * handle two fingers on one button, but only this one is impossible to leave stuck:
 * there is no counter that can drift, so a pointer lost to a cancelled gesture or a
 * dropped UP event cannot strand a button held forever. Recomputing costs a loop
 * over at most a handful of pointers.
 */
public final class TouchPad {

    /**
     * How far past its drawn edge a control can be pressed. Thumbs are wide and
     * land low of where the player is aiming; see {@link TouchLayout.Geometry#hit}.
     */
    private static final float PRESS_SLOP = 1.25f;

    /**
     * How far a finger already holding a button may drift before it releases.
     * Larger than {@link #PRESS_SLOP} so that a thumb rolling on a button it is
     * deliberately holding does not chatter, while a deliberate slide off it still
     * lets go.
     */
    private static final float RELEASE_SLOP = 1.85f;

    /**
     * Dead centre of the analog stick. Deliberately tiny: the N64-accurate deadzone
     * that actually matters is applied natively in {@code controls.cpp}
     * ({@code inner_deadzone}), and stacking a second large one here would eat the
     * slow-walk range the game has. This exists only to keep a still thumb from
     * reporting a few thousandths of drift.
     */
    private static final float STICK_DEADZONE = 0.06f;
    /**
     * Issue #7, d-pad mode: the dead centre (a resting thumb presses nothing) and the diagonal band. A direction counts when the
     * thumb's offset along it is more than sin(22.5 deg) of its distance from the centre: eight equal 45-degree sectors, so a
     * thumb slid between two arms presses both (a diagonal) and a thumb on an arm presses that one.
     */
    private static final float DPAD_DEADZONE = 0.28f;
    private static final float DPAD_SECTOR = 0.3827f;
    /** Issue #7: the stick's place is a d-pad sending SDL d-pad buttons (Settings -> Controls -> Touch movement). */
    private boolean dpad;

    /** What a single live pointer is currently doing. */
    private static final class Pointer {
        final TouchControl control;
        /** Stick only: current normalised offset from the base, in [-1, 1]. */
        float stickX;
        float stickY;
        /** D-pad mode only: the SDL d-pad buttons this finger presses (a bit per button). */
        int dpadMask;
        /** Buttons only: cleared when the finger drifts past RELEASE_SLOP. */
        boolean holding = true;

        Pointer(TouchControl control) {
            this.control = control;
        }
    }

    private final Map<Integer, Pointer> pointers = new HashMap<>();

    /**
     * Stick response, 0..100, from the game's settings.
     *
     * <p>Turned into a gamma exponent by {@link #stickGamma()}: the thumb's distance
     * from the centre is raised to that power before being sent. 100 is linear.
     */
    private int stickSensitivity = 50;

    private TouchLayout layout;
    private float width;
    private float height;
    private float insetLeft;
    private float insetTop;
    private float insetRight;
    private float insetBottom;

    /** Cached resolved geometry, smallest control first — see {@link #controlAt}. */
    private List<TouchLayout.Geometry> resolved = new ArrayList<>();

    private int buttonMask;
    private final float[] axes = new float[TouchControl.Sdl.AXIS_COUNT];

    /** Set for one poll after the mask gains a bit, so the view can buzz. */
    private boolean pressedThisEvent;

    public TouchPad(TouchLayout layout) {
        this.layout = layout;
    }

    public void setLayout(TouchLayout layout) {
        this.layout = layout;
        resolve();
    }

    public TouchLayout layout() {
        return layout;
    }

    /** Stick response from the game config, 0..100. Clamped; out-of-range is ignored. */
    public void setStickSensitivity(int sensitivity) {
        this.stickSensitivity = Math.max(0, Math.min(100, sensitivity));
    }

    public int stickSensitivity() {
        return stickSensitivity;
    }

    /**
     * Exponent applied to the stick's magnitude.
     *
     * <p>1.0 (sensitivity 100) sends the thumb's distance from centre unchanged. That
     * is linear, and linear is the problem: the stick is roughly 9 mm across on a
     * 450 dpi phone, so the whole walking band sits inside about 4.5 mm of travel and
     * a slow walk cannot be held. Raising the magnitude to a power above 1 stretches
     * the low end — at 1.75, a thumb 30% out sends 13% rather than 30% — while 1.0 at
     * the rim is unchanged, so nothing is lost at the top.
     */
    private float stickGamma() {
        return 1.0f + (1.0f - stickSensitivity / 100.0f) * 1.5f;
    }

    public void setSurface(float width, float height,
                           float insetLeft, float insetTop,
                           float insetRight, float insetBottom) {
        this.width = width;
        this.height = height;
        this.insetLeft = insetLeft;
        this.insetTop = insetTop;
        this.insetRight = insetRight;
        this.insetBottom = insetBottom;
        resolve();
    }

    /**
     * Recompute pixel geometry, ordered smallest-first.
     *
     * <p>The order is the hit-test priority. Slop regions overlap — the stick's is
     * large and sits near B, the C diamond's members nearly touch — and without an
     * order the winner would depend on enum declaration order. Smallest-first means
     * the most precise target always wins, so a deliberate press on a small C button
     * is never swallowed by the stick's generous margin.
     */
    /** Issue #7: the stick control is drawn and read as a d-pad. A finger on it is dropped on a switch (no direction stays held). */
    public void setDpad(boolean on) {
        if (on == dpad) {
            return;
        }
        dpad = on;
        clear();
    }

    public boolean isDpad() {
        return dpad;
    }

    /**
     * What a touch-look battle leaves out (BACKLOG #14, owner 12-24 "Buttons in battle"), not drawn and not hit: 0 nothing; 1 the title: A/B/X/Y
     * (the game's own answers are under them); 2 a battle: also Run, START and R, which do nothing there that a tap does not, and FF moves clear
     * of the game's Back button ({@link TouchLayout#battleFf}); 3 a battle with a list open under the stick: also the stick.
     */
    private int battle;
    /** FF is drawn at its battle place. Follows {@link #battle} once no finger is on it, so a held FF keeps going as a battle begins or ends. */
    private boolean ffMoved;

    public void setBattle(int state) {
        if (state == battle) {
            return;
        }
        battle = state;
        // a button held as it goes would stay held: release those fingers only (review N9: a held stick / d-pad or FF keeps going as the
        // battle starts)
        if (pointers.values().removeIf(p -> isLeftOut(p.control))) {
            recompute();
        }
        placeFf();
        resolve();
    }

    /**
     * "Buttons in menus" (0.9.2, owner 12-25), from the game (padui_menu_row): 0 = as on the field. Low 15 bits: the bottom edge of the
     * menu page that is up, in 1/16383 of the surface's height, + 1: A / B / X / Y stand as a row under it ({@link TouchLayout#menuRow});
     * bits 16..19: which of A, B, X, Y. {@link #MENU_HIDE}: the touch look's menus, the four are left out.
     */
    private int menuRow;
    public static final int MENU_HIDE = 1 << 20;
    /** The row as resolved, or null: the diamond. */
    private java.util.Map<TouchControl, TouchLayout.Geometry> row;

    public void setMenuRow(int state) {
        if (state == menuRow) {
            return;
        }
        menuRow = state;
        resolve();
    }

    /** Where the row under a menu page begins (pixels from the left), or 0 without one: the game's prompt line ends before it. */
    public float menuRowLeft() {
        float left = 0f;
        if (row != null) {
            for (TouchLayout.Geometry g : row.values()) {
                left = left == 0f ? g.cx - g.rx : Math.min(left, g.cx - g.rx);
            }
        }
        return left;
    }

    private boolean isLeftOut(TouchControl c) {
        return (menuRow & MENU_HIDE) != 0 && c.isFace()
                || battle >= 1 && c.isFace()
                || battle >= 2 && (c == TouchControl.RUN || c == TouchControl.START || c == TouchControl.R)
                || battle >= 3 && c == TouchControl.STICK;
    }

    /** @return true if FF has to be placed again */
    private boolean placeFf() {
        boolean want = battle >= 2;
        if (want == ffMoved) {
            return false;
        }
        for (Pointer p : pointers.values()) {
            if (p.control == TouchControl.FF) {
                return false;
            }
        }
        ffMoved = want;
        return true;
    }

    private boolean editing;

    /** The layout editor is open: the Map button is there to be moved. */
    public void setEditing(boolean on) {
        editing = on;
        resolve();
    }

    /** There is a map to show where the party is: the Map button is there. */
    private boolean mapHere;

    /** @return true if that is new */
    public boolean setMapHere(boolean here) {
        if (here == mapHere) {
            return false;
        }
        mapHere = here;
        resolve();
        return true;
    }

    /** The Map button in {@link #buttonMask}; it is no button of the gamepad, the game gets a call instead ({@link #consumeMap}). */
    private static final int MAP_BIT = 1 << 30;
    private boolean mapPressed;

    /** True if the Map button was newly pressed. */
    public boolean consumeMap() {
        boolean was = mapPressed;
        mapPressed = false;
        return was;
    }

    private void resolve() {
        List<TouchLayout.Geometry> list = new ArrayList<>();
        int top = menuRow & 0x7fff;
        row = top > 0 && height > 0f
                ? layout.menuRow(menuRow >> 16 & 15, (top - 1) / 16383f * height, width, height, insetLeft, insetTop, insetRight, insetBottom)
                : null;
        for (TouchControl c : TouchControl.values()) {
            if (layout.isVisible(c) && !isLeftOut(c) && (editing || mapHere || c != TouchControl.MAP)) {
                TouchLayout.Geometry g = layout.geometry(c, width, height,
                        insetLeft, insetTop, insetRight, insetBottom);
                if (c == TouchControl.FF && ffMoved) {
                    g = layout.battleFf(g, width, height, insetLeft, insetTop, insetRight, insetBottom, PRESS_SLOP);
                }
                if (row != null && c.isFace()) {
                    g = row.get(c);
                    if (g == null) {
                        continue;  // not on this page
                    }
                }
                list.add(g);
            }
        }
        list.sort((a, b) -> Float.compare(a.rx * a.ry, b.rx * b.ry));
        // a button that moved or went while a finger was on it is let go: that finger pressed what was there before (A at its old place as
        // a menu opens, B in the row as the menu closes)
        List<TouchLayout.Geometry> before = resolved;
        resolved = list;
        if (before != null && pointers.values().removeIf(p -> moved(p.control, before))) {
            recompute();
        }
    }

    private boolean moved(TouchControl c, List<TouchLayout.Geometry> before) {
        TouchLayout.Geometry now = geometryFor(c), was = null;
        for (TouchLayout.Geometry g : before) {
            if (g.control == c) {
                was = g;
            }
        }
        if (was == null) {
            return false;
        }
        return now == null || Math.abs(now.cx - was.cx) > 1f || Math.abs(now.cy - was.cy) > 1f;
    }

    /** Resolved geometry for drawing, in hit-test order. */
    public List<TouchLayout.Geometry> geometry() {
        return resolved;
    }

    public TouchLayout.Geometry geometryFor(TouchControl control) {
        for (TouchLayout.Geometry g : resolved) {
            if (g.control == control) {
                return g;
            }
        }
        return null;
    }

    /** Which control a point presses, or null. Exposed for the settings handle's
     *  click-on-release handling in {@link TouchOverlayView}. */
    public TouchControl controlAt(float x, float y) {
        TouchLayout.Geometry g = geometryAt(x, y);
        return g == null ? null : g.control;
    }

    private TouchLayout.Geometry geometryAt(float x, float y) {
        for (TouchLayout.Geometry g : resolved) {
            if (g.hit(x, y, PRESS_SLOP)) {
                return g;
            }
        }
        return null;
    }

    // ------------------------------------------------------------------- events

    /** @return true if this press landed on a control (and so should be consumed). */
    public boolean pointerDown(int pointerId, float x, float y) {
        TouchLayout.Geometry g = geometryAt(x, y);
        if (g == null) {
            return false;
        }
        Pointer p = new Pointer(g.control);
        pointers.put(pointerId, p);
        update(p, g, x, y);
        recompute();
        return true;
    }

    public void pointerMove(int pointerId, float x, float y) {
        Pointer p = pointers.get(pointerId);
        if (p == null) {
            return;
        }
        TouchLayout.Geometry g = geometryFor(p.control);
        if (g != null) {
            update(p, g, x, y);
        }
        recompute();
    }

    public void pointerUp(int pointerId) {
        if (pointers.remove(pointerId) != null) {
            recompute();
            if (placeFf()) {
                resolve();
            }
        }
    }

    /**
     * Drop every pointer. Called on ACTION_CANCEL and whenever the overlay stops
     * being shown — without it, a button held at the moment a gesture was stolen by
     * the system (a notification pull-down, a back swipe) would stay held forever.
     */
    public void clear() {
        if (!pointers.isEmpty()) {
            pointers.clear();
            recompute();
            if (placeFf()) {
                resolve();
            }
        }
    }

    /** Recompute one pointer's contribution from its current position. */
    private void update(Pointer p, TouchLayout.Geometry g, float x, float y) {
        switch (p.control.kind) {
            case STICK: {
                float dx = (x - g.cx) / g.rx;
                float dy = (y - g.cy) / g.ry;
                float len = (float) Math.sqrt(dx * dx + dy * dy);
                if (dpad) {
                    // Issue #7: no analog output; the direction (8 ways) becomes d-pad buttons, also with the thumb past the rim.
                    p.stickX = 0f;
                    p.stickY = 0f;
                    int m = 0;
                    if (len >= DPAD_DEADZONE) {
                        if (dx > DPAD_SECTOR * len) m |= 1 << TouchControl.Sdl.BUTTON_DPAD_RIGHT;
                        if (dx < -DPAD_SECTOR * len) m |= 1 << TouchControl.Sdl.BUTTON_DPAD_LEFT;
                        if (dy > DPAD_SECTOR * len) m |= 1 << TouchControl.Sdl.BUTTON_DPAD_DOWN;
                        if (dy < -DPAD_SECTOR * len) m |= 1 << TouchControl.Sdl.BUTTON_DPAD_UP;
                    }
                    p.dpadMask = m;
                    break;
                }
                if (len < STICK_DEADZONE) {
                    p.stickX = 0f;
                    p.stickY = 0f;
                } else {
                    if (len > 1f) {
                        // Clamp to the rim but keep the direction, so the stick stays
                        // at full tilt while the finger travels outside the ring.
                        dx /= len;
                        dy /= len;
                        len = 1f;
                    }
                    // Shape the magnitude, not the components, so the direction the
                    // thumb is pointing is preserved exactly; only how far it counts
                    // as pushed changes. See stickGamma().
                    float shaped = (float) Math.pow(len, stickGamma());
                    float scale = shaped / len;
                    p.stickX = dx * scale;
                    p.stickY = dy * scale;
                }
                break;
            }
            default:
                p.holding = g.hit(x, y, RELEASE_SLOP);
                break;
        }
    }

    /** Rebuild the mask and axes from every live pointer. */
    private void recompute() {
        int previous = buttonMask;
        int mask = 0;
        Arrays.fill(axes, 0f);

        for (Pointer p : pointers.values()) {
            switch (p.control.kind) {
                case STICK:
                    mask |= p.dpadMask;  // issue #7: d-pad mode (0 in stick mode)
                    // Two fingers on one stick is not a thing a hand does, but if it
                    // happens the larger deflection wins rather than the sum.
                    if (Math.abs(p.stickX) > Math.abs(axes[TouchControl.Sdl.AXIS_LEFTX])) {
                        axes[TouchControl.Sdl.AXIS_LEFTX] = p.stickX;
                    }
                    if (Math.abs(p.stickY) > Math.abs(axes[TouchControl.Sdl.AXIS_LEFTY])) {
                        axes[TouchControl.Sdl.AXIS_LEFTY] = p.stickY;
                    }
                    break;
                default:
                    if (!p.holding) {
                        break;
                    }
                    if (p.control == TouchControl.MAP) {
                        mask |= MAP_BIT;
                    }
                    if (p.control.sdlButton != TouchControl.Sdl.NONE) {
                        mask |= 1 << p.control.sdlButton;
                    }
                    if (p.control.sdlAxis != TouchControl.Sdl.NONE) {
                        // Z and R are analog triggers in the stock mapping. A touch
                        // press is binary, so it reports a fully pulled trigger.
                        axes[p.control.sdlAxis] = 1.0f;
                    }
                    break;
            }
        }

        // Buzz on any 0 -> 1 transition, and only then: a second finger arriving on a
        // button that is already held must not retrigger it.
        // Accumulated, not assigned: recompute() runs once per pointer while
        // consumePressed() is read once per MotionEvent. Assigning would let the next
        // pointer's recompute (whose `previous` already holds the new bit) erase a real
        // 0->1 edge -- e.g. a finger sliding back onto a button while another finger is
        // moving would get no buzz. Cleared in consumePressed.
        pressedThisEvent |= (mask & ~previous) != 0;
        mapPressed |= (mask & ~previous & MAP_BIT) != 0;
        buttonMask = mask;
    }

    /** True if a control was newly pressed by the event just processed. */
    public boolean consumePressed() {
        boolean was = pressedThisEvent;
        pressedThisEvent = false;
        return was;
    }

    public int buttonMask() {
        return buttonMask & ~MAP_BIT;
    }

    public float[] axes() {
        return axes;
    }

    /** Whether a given control is currently held, for drawing it lit. */
    public boolean isHeld(TouchControl control) {
        for (Pointer p : pointers.values()) {
            if (p.control != control) {
                continue;
            }
            if (control.kind == TouchControl.Kind.STICK) {
                return true;
            }
            if (p.holding) {
                return true;
            }
        }
        // Otherwise lit if any finger is holding the same SDL button, so what is drawn
        // as held always matches what is actually being sent.
        if (control.sdlButton != TouchControl.Sdl.NONE) {
            return (buttonMask & (1 << control.sdlButton)) != 0;
        }
        return false;
    }

    /** Issue #7: the d-pad buttons held now, for drawing the pressed arms. */
    public int dpadMask() {
        int m = (1 << TouchControl.Sdl.BUTTON_DPAD_UP) | (1 << TouchControl.Sdl.BUTTON_DPAD_DOWN)
                | (1 << TouchControl.Sdl.BUTTON_DPAD_LEFT) | (1 << TouchControl.Sdl.BUTTON_DPAD_RIGHT);
        return buttonMask & m;
    }

    /** Current stick deflection, for drawing the knob. */
    public float stickX() {
        return axes[TouchControl.Sdl.AXIS_LEFTX];
    }

    public float stickY() {
        return axes[TouchControl.Sdl.AXIS_LEFTY];
    }
}
