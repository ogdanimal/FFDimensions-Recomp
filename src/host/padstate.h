/* Per-pad stick and trigger state (owner 12-12; Fable N17 / N18), shared by both window hosts through winopts.c. No SDL: included by
 * winopts.c only (its state is static) and by tools/win/padstate-test.c, the unit test. */
#ifndef FFD_PADSTATE_H
#define FFD_PADSTATE_H

/* owner 12-12: two gamepads, either one plays: each pad keeps its own left stick and the one pushed furthest counts, so a resting
 * second pad (its 0, 0 events) cannot cancel the first. Fable N18: the same for the triggers (a trigger counts as held while any pad
 * holds it). Up to 4 pads (a 5th shares slot 0); a removed pad frees its slot (padstate_release). */
static struct { unsigned id; float x, y; int used, trig[2]; } g_pad[4];
static int pad_slot(unsigned which) {
    for (int i = 0; i < 4; i++) if (g_pad[i].used && g_pad[i].id == which) return i;
    for (int i = 0; i < 4; i++)
        if (!g_pad[i].used) { g_pad[i].used = 1; g_pad[i].id = which; g_pad[i].x = g_pad[i].y = 0; g_pad[i].trig[0] = g_pad[i].trig[1] = 0; return i; }
    return 0;
}
static int trig_any(int t) {
    for (int i = 0; i < 4; i++) if (g_pad[i].used && g_pad[i].trig[t]) return 1;
    return 0;
}
static void padstate_stick(unsigned which, int axis_y, float v, float *x, float *y) {
    int k = pad_slot(which);
    if (axis_y) g_pad[k].y = v; else g_pad[k].x = v;
    float best = -1;
    for (int i = 0; i < 4; i++) {
        if (!g_pad[i].used) continue;
        float m = g_pad[i].x * g_pad[i].x + g_pad[i].y * g_pad[i].y;
        if (m > best) { best = m; *x = g_pad[i].x; *y = g_pad[i].y; }
    }
}
/* a trigger axis value (0..32767) of pad `which`, t 0 = left, 1 = right: on at 0.6, off below 0.3 (per pad). Returns the new held state
 * of that trigger over all pads (1 / 0) when it changed, else -1. A second pad's trigger at rest no longer releases the first's. */
static int padstate_trigger(unsigned which, int t, int value) {
    int k = pad_slot(which), before = trig_any(t);
    g_pad[k].trig[t] = g_pad[k].trig[t] ? value > 9830 : value > 19660;
    int after = trig_any(t);
    return after != before ? after : -1;
}
/* Fable N17: a removed pad's slot is freed (a Bluetooth pad reconnects with a new id: 4 reconnects filled the slots, and a 5th pad then
 * shared slot 0 with another pad's stick). Returns a mask of the triggers (1 left, 2 right) no pad holds any more because of it. */
static int padstate_release(unsigned which) {
    int before0 = trig_any(0), before1 = trig_any(1);
    for (int i = 0; i < 4; i++)
        if (g_pad[i].used && g_pad[i].id == which) g_pad[i].used = 0;
    return (before0 && !trig_any(0)) | (before1 && !trig_any(1)) << 1;
}

/* the stick as a d-pad (the menus): one direction at a time, the stronger one (M 12-23: a push a little aside moved the hand and changed the value of the row it
 * left). v: up, down, left, right; cur: the one held (0..3) or -1. A held one stays until it falls to `off`, or another is past `onv` and clearly stronger */
static int padstate_dpad(const float v[4], int cur, float onv, float off) {
    int best = 0;
    for (int k = 1; k < 4; k++) if (v[k] > v[best]) best = k;
    if (cur >= 0 && v[cur] > off && !(best != cur && v[best] > onv && v[best] > v[cur] * 1.3f)) return cur;
    return v[best] > onv ? best : -1;
}

#endif
