package com.ffdimensions.recomp.touch;

import java.util.ArrayList;
import java.util.EnumMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;

/**
 * Where every on-screen control sits, how big it is, and whether it is shown.
 *
 * <p>Deliberately free of any {@code android.view} / {@code android.graphics} type.
 * The layout is the part of the overlay with real arithmetic in it — normalisation,
 * scaling, clamping, the C-diamond derivation — so it is kept as plain Java,
 * separate from drawing (see docs/touch-controls.md).
 *
 * <h2>Coordinates</h2>
 * Positions are stored <b>normalised</b> — {@code (0,0)} is the top-left of the
 * usable surface and {@code (1,1)} the bottom-right — so one saved layout is
 * correct on any screen size or aspect ratio. Sizes are <b>not</b> normalised the
 * same way: they are multiples of a single {@code unit}, computed by
 * {@link #sizingUnit}, which is the height of the widest 16:9 box that fits the
 * surface. Sizing against width alone would make every button grow on a 21:9 device,
 * which is the one place there is least room for one; sizing against height alone
 * oversizes them on a squat screen, where the height is nearly the width and the
 * buttons then collide. Taking the smaller of the two is what makes one layout hold
 * from 4:3 to 21:9.
 *
 * <p>The C cluster is stored as a <em>single</em> anchor plus a spread, not four
 * independent positions. The four C buttons are small and always move together on a
 * real pad; giving the editor one handle for the diamond keeps them in formation and
 * makes the cluster possible to place with a thumb.
 */
public final class TouchLayout {

    /** Serialisation version, so a future layout change can migrate rather than reset. */
    public static final int VERSION = 1;

    /** Bounds for the global size multiplier the settings screen offers. */
    public static final float SCALE_MIN = 0.65f;
    public static final float SCALE_MAX = 1.60f;

    /** Bounds for overlay opacity. Never fully opaque: it sits over the game. */
    public static final float OPACITY_MIN = 0.15f;
    public static final float OPACITY_MAX = 0.95f;

    /** When the overlay is shown at all. */
    public enum Visibility {
        /** Show until a gamepad is used, then hide until the screen is touched. */
        AUTO,
        /** Always draw the overlay, even with a controller attached. */
        ALWAYS,
        /** Never draw it — the pre-existing controller-only behaviour. */
        NEVER
    }

    /** A control's placement: normalised centre plus a size multiplier of its own. */
    public static final class Placement {
        public float x;
        public float y;
        public float scale;
        public boolean visible;

        Placement(float x, float y, float scale, boolean visible) {
            this.x = x;
            this.y = y;
            this.scale = scale;
            this.visible = visible;
        }

        Placement copy() {
            return new Placement(x, y, scale, visible);
        }
    }

    private final Map<TouchControl, Placement> placements = new EnumMap<>(TouchControl.class);

    public Visibility visibility = Visibility.AUTO;
    public float globalScale = 1.0f;
    public float opacity = 0.55f;
    public boolean haptics = true;

    /**
     * How far apart the four C buttons sit, as a multiple of one C button's radius.
     * 2.35 leaves a visible gap at the diamond's waist, which is what stops a thumb
     * aimed at C-Up from catching C-Left on the way.
     */
    /**
     * Owner 12-14 (v0.1.4, issue #6): whether the player moved controls in the layout editor. While false, the controls sit where
     * {@link #defaultCentre} puts them for the surface's shape (clear of what the game draws: the stick and the diamond in the side
     * strips outside the 16:9 picture on wider screens, in the middle band on 16:9; the menu and Start at the top), and the stored
     * x / y are ignored; per-control and global sizes still apply. The first move in the editor freezes those positions into the
     * stored ones ({@link #freeze}). A saved layout from before this flag counts as moved when its positions differ from the old
     * defaults ({@link #defaults}).
     */
    public boolean placed;

    /**
     * The Map button (owner 12-28): whether the player moved it. While false it stands under R, clear of the pad's other buttons;
     * once moved it stays where it is. Apart from {@link #placed}: moving a button of the pad does not pin this one, nor the other way round.
     */
    public boolean mapMoved;

    public float cSpread = 1.75f;  /* FFD port: the face diamond (bigger buttons than the C cluster, so a smaller multiple) */

    private TouchLayout() {}

    /**
     * The stock layout, in the arrangement a phone held in two hands wants: stick
     * under the left thumb, A/B under the right thumb with the C diamond just above
     * them, and the three triggers along the top edge under the index fingers.
     *
     * <p>The vertical placement is biased low on purpose: thumbs rest at the bottom
     * corners, and the middle of the screen is where the player character and what
     * they are walking towards live — the things a hand should never be covering.
     */
    public static TouchLayout defaults() {
        TouchLayout l = new TouchLayout();

        // Left thumb.
        l.placements.put(TouchControl.STICK, new Placement(0.145f, 0.660f, 1.0f, true));

        // Right thumb: the A/B/X/Y diamond (FFD port). One handle, Y, at its top; the
        // other three carry only scale/visibility and are placed from it in geometry().
        l.placements.put(TouchControl.Y, new Placement(0.865f, 0.380f, 1.0f, true));
        l.placements.put(TouchControl.B, new Placement(0f, 0f, 1.0f, true));
        l.placements.put(TouchControl.A, new Placement(0f, 0f, 1.0f, true));
        l.placements.put(TouchControl.X, new Placement(0f, 0f, 1.0f, true));

        // Index fingers, in the top corners.
        l.placements.put(TouchControl.L, new Placement(0.075f, 0.075f, 1.0f, true));
        l.placements.put(TouchControl.R, new Placement(0.925f, 0.075f, 1.0f, true));
        // The triggers beside them, toward the middle: Run (left trigger), FF (right trigger).
        l.placements.put(TouchControl.RUN, new Placement(0.205f, 0.075f, 1.0f, true));
        l.placements.put(TouchControl.FF, new Placement(0.795f, 0.075f, 1.0f, true));

        // Centre, out of the way of both thumbs.
        l.placements.put(TouchControl.START, new Placement(0.560f, 0.905f, 1.0f, true));
        l.placements.put(TouchControl.MENU, new Placement(0.440f, 0.905f, 1.0f, true));

        l.placements.put(TouchControl.MAP, new Placement(0.925f, 0.205f, 1.0f, true));  // used once it is moved (mapMoved)

        return l;
    }

    public Placement placement(TouchControl control) {
        Placement p = placements.get(control);
        if (p == null) {
            // A control absent from a persisted layout (an older save, a hand-edited
            // file) falls back to its stock placement rather than vanishing.
            p = defaults().placements.get(control).copy();
            placements.put(control, p);
        }
        return p;
    }

    public boolean isVisible(TouchControl control) {
        return placement(control).visible;
    }

    // ----------------------------------------------------------------- geometry

    /** A control resolved to pixels for one particular surface size. */
    public static final class Geometry {
        public final TouchControl control;
        /** Centre, in pixels. */
        public final float cx;
        public final float cy;
        /** Half-width. For round controls this is the radius. */
        public final float rx;
        /** Half-height. Equal to {@link #rx} for everything but SHOULDER. */
        public final float ry;

        /** No press above this line, whatever the slop: a button of the row under a menu page never takes a tap meant for the page's last row. */
        public final float minY;

        Geometry(TouchControl control, float cx, float cy, float rx, float ry) {
            this(control, cx, cy, rx, ry, Float.NEGATIVE_INFINITY);
        }

        Geometry(TouchControl control, float cx, float cy, float rx, float ry, float minY) {
            this.control = control;
            this.cx = cx;
            this.cy = cy;
            this.rx = rx;
            this.ry = ry;
            this.minY = minY;
        }

        /**
         * Whether a point presses this control.
         *
         * <p>{@code slop} widens the target past what is drawn. Touch targets need to
         * be bigger than they look — a thumb's contact patch is wide and its reported
         * centre sits below where the player thinks they are pressing — but drawing
         * them that big would bury the game. Every emulator front-end that feels good
         * to play does this; the artwork is the label, not the hitbox.
         */
        public boolean hit(float x, float y, float slop) {
            if (y < minY) {
                return false;
            }
            float dx = (x - cx) / (rx * slop);
            float dy = (y - cy) / (ry * slop);
            return dx * dx + dy * dy <= 1.0f;
        }
    }

    /**
     * Base sizes, as multiples of the surface's short edge, before any scaling.
     * FFD port: the four face buttons share one size.
     */
    private static float baseRadius(TouchControl control) {
        switch (control) {
            case STICK:   return 0.150f;
            case Y: case B: case A: case X:
                          return 0.068f;
            case L: case R: case RUN: case FF: case MAP:
                          return 0.062f;
            case START: case MENU:
                          return 0.042f;
            default:      return 0.060f;
        }
    }

    /**
     * Resolve one control to pixels within a surface of {@code w} x {@code h},
     * inset by the safe-area insets so nothing lands under a display cutout or a
     * gesture bar.
     */
    public Geometry geometry(TouchControl control, float w, float h,
                             float insetLeft, float insetTop,
                             float insetRight, float insetBottom) {
        float availW = Math.max(1f, w - insetLeft - insetRight);
        float availH = Math.max(1f, h - insetTop - insetBottom);
        float unit = sizingUnit(availW, availH);

        Placement p = placement(control);
        if (control == TouchControl.MAP && !mapMoved) {
            return mapPlace(p.scale, w, h, insetLeft, insetTop, insetRight, insetBottom);
        }
        float scale = clamp(globalScale, SCALE_MIN, SCALE_MAX) * p.scale;
        float r = baseRadius(control) * unit * scale;

        float cx;
        float cy;
        float[] d = placed ? null : fitted(w, h, insetLeft, insetTop, insetRight, insetBottom).at.get(control);
        if (d != null) {
            cx = d[0];
            cy = d[1];
            r = d[2];
        } else if (control.isFace() && control != TouchControl.Y) {
            // Derived from the Y anchor so the diamond moves as one piece.
            Placement anchor = placement(TouchControl.Y);
            float anchorR = baseRadius(TouchControl.Y) * unit
                    * clamp(globalScale, SCALE_MIN, SCALE_MAX) * anchor.scale;
            float spread = anchorR * cSpread;
            float ax = insetLeft + anchor.x * availW;
            float ay = insetTop + anchor.y * availH + spread; // diamond centre
            switch (control) {
                case B:  cx = ax + spread; cy = ay;          break;
                case A:  cx = ax;          cy = ay + spread; break;
                default: cx = ax - spread; cy = ay;          break; // X
            }
        } else {
            cx = insetLeft + p.x * availW;
            cy = insetTop + p.y * availH;
        }

        float rx = r;
        float ry = r;
        if (control.kind == TouchControl.Kind.SHOULDER) {
            // Wider than tall: a trigger is reached with the side of an index finger,
            // which is a long contact patch across the top edge, not a round one.
            rx = r * SHOULDER_RX;
            ry = r * SHOULDER_RY;
        }

        // Last line of defence: nothing may hang off the usable rect, whatever the
        // aspect ratio and wherever the player dragged it. A control half off the
        // screen is half unpressable, and on the C diamond that would silently cost a
        // whole direction. Clamping can nudge one C member out of formation on an
        // extreme aspect, which is a far smaller problem than losing it off the edge.
        cx = clamp(cx, insetLeft + rx, insetLeft + availW - rx);
        cy = clamp(cy, insetTop + ry, insetTop + availH - ry);

        return new Geometry(control, cx, cy, rx, ry);
    }

    /**
     * The Map button's place as long as the player has not moved it (owner 12-28): right under R, as large, their right edges in line. Where another
     * control stands there (a wide screen, a large Size, the player's own layout): the nearest free place, never in the middle of the screen.
     */
    private Geometry mapPlace(float own, float w, float h, float insetLeft, float insetTop, float insetRight, float insetBottom) {
        float availW = Math.max(1f, w - insetLeft - insetRight), availH = Math.max(1f, h - insetTop - insetBottom);
        float unit = sizingUnit(availW, availH), gap = 0.013f * unit, right = insetLeft + availW, bottom = insetTop + availH, mid = insetLeft + availW / 2f;
        List<Geometry> others = new ArrayList<>();
        for (TouchControl c : TouchControl.values()) {
            if (c != TouchControl.MAP && isVisible(c)) {
                others.add(geometry(c, w, h, insetLeft, insetTop, insetRight, insetBottom));
            }
        }
        Geometry r = geometry(TouchControl.R, w, h, insetLeft, insetTop, insetRight, insetBottom);
        for (float k = own; r.cx > mid && k > 0.6f * own; k *= 0.98f) {  /* under R, a little smaller if need be (a large Size) */
            float x = Math.min(r.cx + r.rx, right) - r.rx * k, y = r.cy + r.ry + gap + r.ry * k;
            if (y + r.ry * k <= bottom && isFree(others, x, y, r.rx * k, r.ry * k, gap)) {
                return new Geometry(TouchControl.MAP, x, y, r.rx * k, r.ry * k);
            }
        }
        for (float k = own; ; k *= 0.95f) {
            float rx = r.rx * k, ry = r.ry * k;
            float wantX = clamp(r.cx + r.rx - rx, insetLeft + rx, Math.max(insetLeft + rx, right - rx));
            float wantY = clamp(r.cy + r.ry + gap + ry, insetTop + ry, Math.max(insetTop + ry, bottom - ry));
            float bestX = wantX, bestY = wantY, best = Float.MAX_VALUE, step = Math.max(1f, ry / 4f);
            for (float y = wantY - step * (float) Math.floor((wantY - insetTop - ry) / step); y <= bottom - ry + 0.01f; y += step) {
                for (float x = wantX - step * (float) Math.floor((wantX - insetLeft - rx) / step); x <= right - rx + 0.01f; x += step) {
                    float far = Math.abs(x - wantX) + Math.abs(y - wantY);
                    if (far < best && Math.abs(x - mid) - rx > 0.06f * availW && isFree(others, x, y, rx, ry, gap)) {
                        best = far;
                        bestX = x;
                        bestY = y;
                    }
                }
            }
            if (best < Float.MAX_VALUE || k < 0.4f * own) {
                return new Geometry(TouchControl.MAP, bestX, bestY, rx, ry);
            }
        }
    }

    private static boolean isFree(List<Geometry> others, float x, float y, float rx, float ry, float gap) {
        for (Geometry g : others) {
            if (Math.abs(g.cx - x) < g.rx + rx + gap - 0.5f && Math.abs(g.cy - y) < g.ry + ry + gap - 0.5f) {
                return false;
            }
        }
        return true;
    }

    /**
     * The default position of a control for this surface (owner 12-14, v0.1.4: nothing the game draws that has to be read or tapped
     * under the default layout): {cx, cy, radius}, or null for the controls that keep their stored default (the shoulders).
     *
     * <p>The game keeps its windows, dialogue and pills inside the centred 16:9 box. Wider screens (20:9 phones) leave a strip each
     * side: the stick fills the left strip (down to 75 % size when the strip is narrow) and the A/B/X/Y diamond sits against the right
     * edge (down to 80 %). Vertically both sit in the middle band (stick centre 40 %, diamond 19-56 %), above the battle windows, the
     * target screen's pills and the dialogue box with its name tag (from about 62 % down), below the shoulders. The menu and Start
     * buttons sit at the top, between Run and FF and clear of the centred banners. Wider than 16:9, every control goes into the
     * strips: L, Run, the stick and the menu button on the left; R, FF, the diamond and Start on the right.
     */
    private float[] defaultCentre(TouchControl control, float w, float h,
                                  float insetLeft, float insetTop, float insetRight, float insetBottom) {
        float availW = Math.max(1f, w - insetLeft - insetRight);
        float availH = Math.max(1f, h - insetTop - insetBottom);
        float unit = sizingUnit(availW, availH);
        float g = clamp(globalScale, SCALE_MIN, SCALE_MAX);
        float strip = Math.max(0f, (w - h * 16f / 9f) / 2f);  /* each side strip outside the game's 16:9 box */
        float m = 0.05f * availH;                              /* edge margin */
        Placement p = placement(control);
        switch (control) {
            case STICK: {
                float r = baseRadius(control) * unit * g * p.scale;
                float cx;
                if (strip > 0f) {
                    r = Math.min(r, Math.max(strip * 0.5f, 0.75f * r));
                    cx = Math.max(insetLeft + r, Math.min(strip - r, insetLeft + m + r));
                } else {
                    cx = insetLeft + m + r;
                }
                return new float[] {cx, insetTop + 0.40f * availH, r};
            }
            case Y: case B: case A: case X: {
                float ar = baseRadius(TouchControl.Y) * unit * g * placement(TouchControl.Y).scale;
                float hw = ar * (cSpread + 1f);  /* the diamond's half width */
                float ds = strip > 0f ? Math.min(1f, Math.max(strip / (2f * hw), 0.8f)) : 1f;
                ar *= ds;
                hw *= ds;
                float spread = ar * cSpread;
                float mm = strip > 0f ? Math.max(0f, Math.min(m, strip - 2f * hw)) : m;
                float ax = w - insetRight - mm - hw, ay = insetTop + (strip > 0f ? 0.40f : 0.375f) * availH;
                float r = baseRadius(control) * unit * g * p.scale * ds;
                switch (control) {
                    case Y:  return new float[] {ax, ay - spread, r};
                    case B:  return new float[] {ax + spread, ay, r};
                    case A:  return new float[] {ax, ay + spread, r};
                    default: return new float[] {ax - spread, ay, r};  // X
                }
            }
            case MENU: case START: {
                float r = baseRadius(control) * unit * g * p.scale;
                if (strip > 0f) {  /* in the strips, below the stick / the diamond (menus fill the 16:9 box to its top) */
                    r = Math.min(r, Math.max(strip * 0.45f, 0.75f * r));
                    return new float[] {control == TouchControl.MENU ? strip / 2f : w - strip / 2f, insetTop + 0.64f * availH, r};
                }
                return new float[] {insetLeft + (control == TouchControl.MENU ? 0.31f : 0.69f) * availW, insetTop + 0.075f * availH, r};
            }
            case L: case RUN: case R: case FF: {
                if (strip <= 0f) {
                    return null;  /* 16:9 and narrower: the stored top-corner defaults */
                }
                /* wider than 16:9: a column in each strip above the stick / the diamond (L, Run left; R, FF right), so the menus'
                 * top line (names, titles) stays clear; narrowed to the strip (to 75 %) */
                float r = baseRadius(control) * unit * g * p.scale;
                r = Math.min(r, Math.max((strip - 0.02f * availH) / (2f * 1.55f), 0.75f * r));
                boolean left = control == TouchControl.L || control == TouchControl.RUN;
                boolean top = control == TouchControl.L || control == TouchControl.R;
                return new float[] {left ? strip / 2f : w - strip / 2f, insetTop + (top ? 0.07f : 0.18f) * availH, r};
            }
            default:
                return null;
        }
    }

    /**
     * FF's place in a touch-look battle (owner 12-24): on 16:9 and narrower its normal place lies on the game's Back / name button, so it goes to
     * START's (left out there), clear of that button by its whole press area and of the attack's name in the middle; only a size that does not
     * fit between the two shrinks. An FF the player put somewhere else stays as it is; one that only got its place stored because another
     * control was moved ({@link #freeze}) counts as not moved. On wider screens it is beside the picture and stays.
     */
    public Geometry battleFf(Geometry g, float w, float h, float insetLeft, float insetTop,
                             float insetRight, float insetBottom, float slop) {
        if (w - h * 16f / 9f > 0f || (placed && !atNormalPlace(g, w, h, insetLeft, insetTop, insetRight, insetBottom))) {
            return g;
        }
        float s = Math.min(w / 640f, h / 384f), x0 = (w - 640f * s) / 2f;  /* the game's 640 x 384 units */
        float left = x0 + 366f * s;    /* the attack's name ends before this */
        float right = x0 + 498f * s;   /* the item list's Back begins at 500, the others further right */
        float k = Math.min(1f, (right - left) / (g.rx * (1f + slop)));
        float start = insetLeft + 0.69f * Math.max(1f, w - insetLeft - insetRight);
        return new Geometry(g.control, Math.min(start, right - g.rx * k * slop), g.cy, g.rx * k, g.ry * k);
    }

    /** {@link #menuRow}: the bits of its mask, and the smallest size (of the button's own) at which the row is still used. */
    public static final int ROW_A = 1, ROW_B = 2, ROW_X = 4, ROW_Y = 8;
    private static final float MENU_ROW_MIN = 0.6f;

    /**
     * "Buttons in menus" (0.9.2, owner 12-25): on a menu page of the controller look A / B / X / Y lay on the menu's words (4:3 and 16:9: Y
     * on "Magic / Skills", X on "Equipment" and "Status", on the Item page on the list). There they stand as a row in the strip under the
     * page, at the right: X Y A B. A and B always have the two right places; X and Y stand left of them when {@code mask} has them (Auto:
     * what the page's prompt line names; All: the four). The strip runs from {@code top} (the page's bottom edge, from the game:
     * padui_menu_row) to the surface's bottom; where it is lower than a button the row is smaller (16:9: about 83 %), and below 60 % it
     * is not used. No press area reaches above {@code top}. A diamond the player put somewhere else stays as it is (as {@link #battleFf}).
     *
     * @return the row's buttons, or null when the diamond stays
     */
    public Map<TouchControl, Geometry> menuRow(int mask, float top, float w, float h, float insetLeft, float insetTop,
                                               float insetRight, float insetBottom) {
        Geometry anchor = geometry(TouchControl.Y, w, h, insetLeft, insetTop, insetRight, insetBottom);
        if (placed && !atNormalPlace(anchor, w, h, insetLeft, insetTop, insetRight, insetBottom)) {
            return null;
        }
        float room = h - insetBottom - top, m = 0.004f * h, r = 0f;
        for (TouchControl c : TouchControl.FACE) {
            r = Math.max(r, geometry(c, w, h, insetLeft, insetTop, insetRight, insetBottom).rx);
        }
        if (r <= 0f || room <= 0f) {
            return null;
        }
        float k = Math.min(1f, (room - 2f * m) / (2f * r));
        if (k < MENU_ROW_MIN) {
            return null;
        }
        float pitch = 2f * r * k * 1.19f, cx = w - insetRight - Math.max(m, 0.02f * h) - r * k, cy = top + room / 2f;
        Map<TouchControl, Geometry> row = new EnumMap<>(TouchControl.class);
        TouchControl[] order = {TouchControl.B, TouchControl.A, TouchControl.Y, TouchControl.X};  /* from the right */
        int[] bit = {ROW_B, ROW_A, ROW_Y, ROW_X};
        for (int i = 0; i < order.length; i++) {
            if ((mask & bit[i]) == 0 || !isVisible(order[i])) {
                continue;
            }
            float cr = geometry(order[i], w, h, insetLeft, insetTop, insetRight, insetBottom).rx * k;
            row.put(order[i], new Geometry(order[i], cx, cy, cr, cr, top));
            cx -= pitch;
        }
        return row;
    }

    private boolean atNormalPlace(Geometry g, float w, float h, float insetLeft, float insetTop, float insetRight, float insetBottom) {
        TouchLayout d = defaults();
        for (int i = 0; i < 2; i++) {  /* the normal places at 100 % and at this size: the size may have been changed since */
            d.globalScale = i == 0 ? 1f : globalScale;
            Geometry n = d.geometry(g.control, w, h, insetLeft, insetTop, insetRight, insetBottom);
            if (Math.abs(n.cx - g.cx) <= 0.004f * w && Math.abs(n.cy - g.cy) <= 0.006f * h) {
                return true;
            }
        }
        return false;
    }

    /** Every control's default place on one surface: {cx, cy, radius}, and the diamond's spread there. */
    private static final class Fitted {
        final Map<TouchControl, float[]> at = new EnumMap<>(TouchControl.class);
        float spread;
    }

    private static final float SHOULDER_RX = 1.55f;  /* half width and half height of a shoulder, times its radius */
    private static final float SHOULDER_RY = 0.72f;
    private static final float SPREAD_MIN = 1.6f;    /* the diamond's tightest spread (its buttons still clear each other; {@link #deserialize}'s limit) */

    /**
     * {@link #defaultCentre} for every control, moved apart where a large Touch size made them overlap (BACKLOG, M 12-20: at 150 % the top
     * buttons ran into each other and Y into FF / R; it began at 130 %, on 20:9 phones at 115 %). Sizes whose controls are clear of each
     * other keep their places and sizes. Otherwise, in this order:
     * <ul>
     * <li>16:9 and narrower: the top row (L, Run, menu | Start, FF, R) spreads from its corner toward the middle; when it would reach the
     * centred banners it shrinks to fit;
     * <li>wider: Run / FF move down below L / R, and the stick below Run;
     * <li>the diamond moves down below R / FF; when its bottom would pass its limit (the dialogue box and the battle windows start there)
     * its buttons move closer together, then shrink;
     * <li>wider: the menu button / Start move down below the stick / the diamond.
     * </ul>
     */
    private Fitted fitted(float w, float h, float insetLeft, float insetTop, float insetRight, float insetBottom) {
        Fitted f = new Fitted();
        f.spread = cSpread;
        float availW = Math.max(1f, w - insetLeft - insetRight);
        float availH = Math.max(1f, h - insetTop - insetBottom);
        float unit = sizingUnit(availW, availH);
        float g = clamp(globalScale, SCALE_MIN, SCALE_MAX);
        for (TouchControl c : TouchControl.values()) {
            if (c == TouchControl.MAP) {
                continue;  /* mapPlace: after all the others */
            }
            float[] d = defaultCentre(c, w, h, insetLeft, insetTop, insetRight, insetBottom);
            if (d == null) {
                Placement p = placement(c);
                d = new float[] {insetLeft + p.x * availW, insetTop + p.y * availH, baseRadius(c) * unit * g * p.scale};
            }
            float hw = halfW(c, d[2]);  /* on the screen first, as geometry keeps it (a cutout can push Start sideways) */
            d[0] = clamp(d[0], insetLeft + hw, Math.max(insetLeft + hw, insetLeft + availW - hw));
            f.at.put(c, d);
        }
        boolean wide = w - h * 16f / 9f > 0f;  /* side strips outside the 16:9 picture (defaultCentre) */
        float gap = 0.013f * unit;             /* the least space kept between two controls */
        float left = insetLeft, right = insetLeft + availW, top = insetTop;
        if (!wide) {
            fitRow(f, TouchControl.L, TouchControl.RUN, TouchControl.MENU, left, 1f, 0.385f * availW, gap, top);
            fitRow(f, TouchControl.R, TouchControl.FF, TouchControl.START, right, -1f, 0.385f * availW, gap, top);
        } else {
            below(f, TouchControl.L, TouchControl.RUN, gap, top);
            below(f, TouchControl.R, TouchControl.FF, gap, top);
            below(f, TouchControl.RUN, TouchControl.STICK, gap, top);
        }

        /* the diamond, below every shoulder on its side */
        float[] y = f.at.get(TouchControl.Y), a = f.at.get(TouchControl.A), b = f.at.get(TouchControl.B), x = f.at.get(TouchControl.X);
        float dtop = top;
        for (TouchControl c : new TouchControl[] {TouchControl.R, TouchControl.FF, TouchControl.START}) {
            if (isVisible(c) && !(wide && c == TouchControl.START)) {  /* (wider: Start is below the diamond) */
                float[] d = f.at.get(c);
                dtop = Math.max(dtop, Math.max(d[1], top + halfH(c, d[2])) + halfH(c, d[2]) + gap);
            }
        }
        float cy = (y[1] + a[1]) / 2f, cx = y[0], s = b[0] - cx;  /* the diamond's centre and spread, in pixels */
        float r = Math.max(Math.max(y[2], a[2]), Math.max(b[2], x[2]));
        if (cy - s - r < dtop) {
            float limit = insetTop + (wide ? 0.66f : 0.64f) * availH;
            float edge = cx + s + r;  /* its right edge stays where it is */
            float half = Math.max((limit - dtop) / 2f, 0.5f * (s + r));
            float k = 1f;
            if (s + r > half) {
                float tight = Math.min(s, SPREAD_MIN * y[2]);
                k = Math.min(1f, half / (tight + r));
                s = k < 1f ? tight * k : half - r;
            }
            float hw = s + r * k;
            cy = dtop + hw;
            cx = edge - hw;
            for (TouchControl c : TouchControl.FACE) {
                f.at.get(c)[2] *= k;
            }
            f.spread = clamp(s / Math.max(1f, y[2]), SPREAD_MIN, 3.5f);
            y[0] = cx;     y[1] = cy - s;
            a[0] = cx;     a[1] = cy + s;
            b[0] = cx + s; b[1] = cy;
            x[0] = cx - s; x[1] = cy;
        }
        if (!wide && !mapMoved && isVisible(TouchControl.MAP) && isVisible(TouchControl.R)) {
            /* the Map button right under R (mapPlace): the diamond makes room for it, as long as it stays above the game's windows */
            float[] d = f.at.get(TouchControl.R);
            float hh = halfH(TouchControl.R, d[2]) * placement(TouchControl.MAP).scale, ry = Math.max(d[1], top + halfH(TouchControl.R, d[2]));
            float end = ry + halfH(TouchControl.R, d[2]) + gap + 2f * hh + gap;
            float start = Math.max(d[0], left + halfW(TouchControl.R, d[2])) + halfW(TouchControl.R, d[2]) - 2f * halfW(TouchControl.R, d[2]) * placement(TouchControl.MAP).scale - gap;
            float down = 0f;
            if (y[0] + y[2] > start) {
                down = Math.max(down, end - (y[1] - y[2]));
            }
            if (b[0] + b[2] > start) {
                down = Math.max(down, end - (b[1] - b[2]));
            }
            if (down > 0f && a[1] + a[2] + down <= insetTop + 0.64f * availH) {
                for (TouchControl c : TouchControl.FACE) {
                    f.at.get(c)[1] += down;
                }
            }
        }
        if (wide) {
            below(f, TouchControl.STICK, TouchControl.MENU, gap, top);
            below(f, TouchControl.A, TouchControl.START, gap, top);
            below(f, TouchControl.B, TouchControl.START, gap, top);
        }
        return f;
    }

    /** One half of the top row, from the screen's corner toward the middle ({@code dir} 1: from the left edge, -1: from the right). */
    private void fitRow(Fitted f, TouchControl c0, TouchControl c1, TouchControl c2, float edge, float dir, float room, float gap, float top) {
        TouchControl[] row = {c0, c1, c2};
        float total = 0f;
        int n = 0;
        boolean clear = true;
        float prev = 0f;  /* the row's extent so far, from the edge */
        for (TouchControl c : row) {
            if (!isVisible(c)) {
                continue;
            }
            float[] d = f.at.get(c);
            float hw = halfW(c, d[2]);
            float at = Math.max((d[0] - edge) * dir, hw);  /* (geometry keeps it on the screen) */
            clear &= n == 0 || at - hw >= prev + 0.5f * gap;
            prev = at + hw;
            total += 2f * hw;
            n++;
        }
        if (clear || n == 0) {
            return;
        }
        float k = Math.min(1f, (room - n * gap) / total);
        prev = 0f;
        for (TouchControl c : row) {
            if (!isVisible(c)) {
                continue;
            }
            float[] d = f.at.get(c);
            d[2] *= k;
            float hw = halfW(c, d[2]);
            float at = Math.max((d[0] - edge) * dir, prev + gap + hw);
            /* leave room for the rest of the row */
            float rest = 0f;
            for (int i = java.util.Arrays.asList(row).indexOf(c) + 1; i < row.length; i++) {
                if (isVisible(row[i])) {
                    rest += gap + 2f * halfW(row[i], f.at.get(row[i])[2] * k);
                }
            }
            at = Math.max(prev + gap + hw, Math.min(at, room - rest - hw));
            d[0] = edge + dir * at;
            prev = at + hw;
        }
    }

    /** Moves {@code c} down until it is clear of {@code above} (when their columns meet); its size stays. */
    private void below(Fitted f, TouchControl above, TouchControl c, float gap, float top) {
        if (!isVisible(above) || !isVisible(c)) {
            return;
        }
        float[] u = f.at.get(above), d = f.at.get(c);
        float uy = Math.max(u[1], top + halfH(above, u[2]));  /* (geometry keeps it on the screen) */
        if (Math.abs(u[0] - d[0]) < halfW(above, u[2]) + halfW(c, d[2])) {
            d[1] = Math.max(d[1], uy + halfH(above, u[2]) + gap + halfH(c, d[2]));
        }
    }

    private static float halfW(TouchControl c, float r) {
        return c.kind == TouchControl.Kind.SHOULDER ? r * SHOULDER_RX : r;
    }

    private static float halfH(TouchControl c, float r) {
        return c.kind == TouchControl.Kind.SHOULDER ? r * SHOULDER_RY : r;
    }

    /**
     * The first move in the layout editor: store every control where the default layout shows it on this surface (the default sizes
     * folded into the per-control scale), then mark the layout as placed, so moving one control leaves the others where they are.
     */
    public void freeze(float w, float h, float insetLeft, float insetTop, float insetRight, float insetBottom) {
        if (placed) {
            return;
        }
        float availW = Math.max(1f, w - insetLeft - insetRight);
        float availH = Math.max(1f, h - insetTop - insetBottom);
        float unit = sizingUnit(availW, availH);
        float g = clamp(globalScale, SCALE_MIN, SCALE_MAX);
        Fitted fit = fitted(w, h, insetLeft, insetTop, insetRight, insetBottom);
        cSpread = fit.spread;
        for (Map.Entry<TouchControl, float[]> e : fit.at.entrySet()) {
            Placement p = placement(e.getKey());
            float[] d = e.getValue();
            float base = baseRadius(e.getKey()) * unit * g;
            if (base > 0f) {
                p.scale = clamp(d[2] / base, 0.5f, 2.0f);
            }
            if (!e.getKey().isFace() || e.getKey() == TouchControl.Y) {
                p.x = clamp01((d[0] - insetLeft) / availW);
                p.y = clamp01((d[1] - insetTop) / availH);
            }
        }
        placed = true;
    }

    /** Whether the stored positions are the old (pre-v0.1.4) defaults: a layout saved before {@link #placed} existed. */
    private boolean atOldDefaults() {
        TouchLayout d = defaults();
        for (TouchControl c : TouchControl.values()) {
            if (c.isFace() && c != TouchControl.Y || c == TouchControl.MAP) {
                continue;  /* placed from Y; by mapPlace */
            }
            Placement a = placement(c), b = d.placement(c);
            if (Math.abs(a.x - b.x) > 1e-4f || Math.abs(a.y - b.y) > 1e-4f) {
                return false;
            }
        }
        return true;
    }

    /**
     * The length every control size is a multiple of.
     *
     * <p>The height of the widest 16:9 box that fits: {@code availH} on a 16:9-or-wider
     * screen, and {@code availW * 9/16} on anything squatter. See the class comment for
     * why neither dimension alone works.
     */
    public static float sizingUnit(float availW, float availH) {
        return Math.min(availH, availW * (9f / 16f));
    }

    /** Keep a normalised position inside the surface. */
    public static float clamp01(float v) {
        return clamp(v, 0f, 1f);
    }

    public static float clamp(float v, float lo, float hi) {
        if (Float.isNaN(v)) {
            return lo;
        }
        return v < lo ? lo : (v > hi ? hi : v);
    }

    // -------------------------------------------------------------- persistence

    /**
     * Serialise to a compact single-line form.
     *
     * <p>Hand-rolled rather than JSON because it is stored in SharedPreferences and
     * read back by this class alone; adding org.json here would buy nothing. The
     * parser below ignores anything it does not recognise, so a layout written by a
     * newer build degrades to defaults for the unknown parts instead of throwing.
     */
    public String serialize() {
        StringBuilder sb = new StringBuilder();
        sb.append("v=").append(VERSION);
        sb.append(";vis=").append(visibility.name());
        sb.append(String.format(Locale.US, ";scale=%.4f;op=%.4f;spread=%.4f;hap=%d;placed=%d",
                globalScale, opacity, cSpread, haptics ? 1 : 0, placed ? 1 : 0));
        for (TouchControl c : TouchControl.values()) {
            Placement p = placement(c);
            sb.append(String.format(Locale.US, ";%s=%.5f,%.5f,%.4f,%d",
                    c.name(), p.x, p.y, p.scale, p.visible ? 1 : 0));
            if (c == TouchControl.MAP) {
                sb.append(mapMoved ? ",1" : ",0");  /* (a version before 0.9.4 does not know MAP and skips it) */
            }
        }
        return sb.toString();
    }

    /** Parse {@link #serialize} output, falling back to defaults for anything bad. */
    public static TouchLayout deserialize(String s) {
        TouchLayout l = defaults();
        if (s == null || s.isEmpty()) {
            return l;
        }
        boolean sawPlaced = false;
        for (String part : s.split(";")) {
            int eq = part.indexOf('=');
            if (eq <= 0) {
                continue;
            }
            String key = part.substring(0, eq);
            String value = part.substring(eq + 1);
            try {
                switch (key) {
                    case "v":
                        continue;
                    case "vis":
                        l.visibility = Visibility.valueOf(value);
                        continue;
                    case "scale":
                        l.globalScale = clamp(Float.parseFloat(value), SCALE_MIN, SCALE_MAX);
                        continue;
                    case "op":
                        l.opacity = clamp(Float.parseFloat(value), OPACITY_MIN, OPACITY_MAX);
                        continue;
                    case "spread":
                        l.cSpread = clamp(Float.parseFloat(value), 1.6f, 3.5f);
                        continue;
                    case "hap":
                        l.haptics = "1".equals(value);
                        continue;
                    case "placed":
                        l.placed = "1".equals(value);
                        sawPlaced = true;
                        continue;
                    default:
                        break;
                }
                TouchControl control = TouchControl.valueOf(key);
                String[] f = value.split(",");
                if (f.length < 4) {
                    continue;
                }
                Placement p = l.placement(control);
                p.x = clamp01(Float.parseFloat(f[0]));
                p.y = clamp01(Float.parseFloat(f[1]));
                p.scale = clamp(Float.parseFloat(f[2]), 0.5f, 2.0f);
                p.visible = "1".equals(f[3]);
                if (control == TouchControl.MAP) {
                    p.visible = true;
                    l.mapMoved = f.length > 4 && "1".equals(f[4]);
                }
            } catch (IllegalArgumentException ignored) {
                // Unknown enum name or unparseable number: keep the default for that
                // key. A corrupt preference must never stop the overlay from drawing.
            }
        }
        if (!sawPlaced) {
            l.placed = !l.atOldDefaults();  /* saved before v0.1.4: moved controls stay where the player put them */
        }
        return l;
    }
}
