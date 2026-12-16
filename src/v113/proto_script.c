/* See proto_script.h. */
#include "proto_script.h"
#include "proto_game.h"
void padui_pointer(void);  /* src/runtime/padui.c */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int ntap, tap_f[128], nte, te_from[16], te_to[16], te_step[16], nhold, hold_a[16], hold_b[16], ndump, dump_f[8], ref_w, ref_h;
static float tap_x[128], tap_y[128], te_x[16], te_y[16], hold_x[16], hold_y[16], hold_dx[16], hold_dy[16];
static const char *dump_file[8];

int proto_script_option(const char *opt, const char *val) {
    if (!val) return 0;
    if (!strcmp(opt, "--tap") && ntap < 128) {
        if (sscanf(val, "%d:%f:%f", &tap_f[ntap], &tap_x[ntap], &tap_y[ntap]) == 3) ntap++;
    } else if (!strcmp(opt, "--tapevery") && nte < 16) {  /* repeatable */
        if (sscanf(val, "%d:%d:%d:%f:%f", &te_from[nte], &te_to[nte], &te_step[nte], &te_x[nte], &te_y[nte]) == 5 && te_step[nte] > 0) nte++;
    } else if (!strcmp(opt, "--hold") && nhold < 16) {
        hold_dx[nhold] = hold_dy[nhold] = 0;  /* FROM:TO:x:y[:dx:dy]: down at x,y, then held at x+dx,y+dy (slide pad) */
        if (sscanf(val, "%d:%d:%f:%f:%f:%f", &hold_a[nhold], &hold_b[nhold], &hold_x[nhold], &hold_y[nhold], &hold_dx[nhold], &hold_dy[nhold]) >= 4) nhold++;
    } else if (!strcmp(opt, "--gcdump") && ndump < 8) {
        dump_f[ndump] = atoi(val);
        dump_file[ndump++] = strchr(val, ':') ? strchr(val, ':') + 1 : "gc.bin";
    } else if (!strcmp(opt, "--script-size")) {
        sscanf(val, "%dx%d", &ref_w, &ref_h);
    } else
        return 0;
    return 1;
}

void proto_script_input(int f, int win_w, int win_h) {
    float sx = ref_w > 0 ? (float)win_w / ref_w : 1, sy = ref_h > 0 ? (float)win_h / ref_h : 1;
    for (int k = 0; k < ntap; k++) {
        int act = f == tap_f[k] ? 0 : f == tap_f[k] + 2 ? 2 : -1;
        if (act < 0) continue;
        if (act == 0) padui_pointer();  /* as a real touch (main_win.c): controller_ui=auto switches to the touch look */
        proto_touch(act, tap_x[k] * sx, tap_y[k] * sy);
        g32_log("frame %d: touch %s at %.0f,%.0f\n", f, act ? "up" : "down", tap_x[k], tap_y[k]);
    }
    for (int k = 0; k < nhold; k++)
        if (f >= hold_a[k] && f <= hold_b[k]) {
            int dn = f == hold_a[k];
            proto_touch(dn ? 0 : f == hold_b[k] ? 2 : 1, (hold_x[k] + (dn ? 0 : hold_dx[k])) * sx, (hold_y[k] + (dn ? 0 : hold_dy[k])) * sy);
        }
    for (int k = 0; k < nte; k++)
        if (f >= te_from[k] && f <= te_to[k] + 2) {
            int ph = (f - te_from[k]) % te_step[k];
            if (ph == 0 && f <= te_to[k]) proto_touch(0, te_x[k] * sx, te_y[k] * sy);
            else if (ph == 2) proto_touch(2, te_x[k] * sx, te_y[k] * sy);
        }
}

void proto_script_after(int f) {
    for (int k = 0; k < ndump; k++)
        if (dump_f[k] == f) {  /* GameClass = *(*g_myApplet), g_myApplet at 1.1.3 vaddr 0x28c808 (B45) */
            gaddr app = gld32(IMG32(0x28c808)), gc = app ? gld32(app) : 0;
            FILE *df = gc ? fopen(dump_file[k], "wb") : NULL;
            if (df) { fwrite(G2H(gc), 1, 0x80000, df); fclose(df); }
            g32_log("--gcdump frame %d: GameClass %#x -> %s\n", f, gc, df ? dump_file[k] : "FAILED");
        }
}
