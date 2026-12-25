/* "Results of your run": a page of Dimensional Rifts, included by settings_folly.inc (which calls fp_pic_draw, fp_pic_do and fp_pic_entry, nothing else).
 * The run's picture (runresult.h) as large as the page allows, below it the ways this system has to pass it on (shareout.h). The picture is made once,
 * when the page opens, and shows that moment. Each way answers in one short line; nothing leaves the computer but by the player's own hand. */
#include "runresult.h"
#include "shareout.h"

static run_picture_t g_pic;
static const char *g_pic_no;     /* why there is no picture, NULL = there is one */
static int g_pic_from, g_pic_hand;  /* the page it was opened from, and the hand's place there */
static uint32_t g_pic_gen;       /* for bp_image: another picture is drawn anew */
static char g_pic_at[1400];      /* the line below the answer: where the file is */

static const datadir_run_t *fp_pic_run(void) { return g_pic_from == FP_ONE || g_pic_from == FP_FIN ? &g_fp_run[g_fp_one] : datadir_run_info(); }
static void fp_pic_open(void) {
    g_pic_from = g_fp;
    g_pic_hand = g_fp_focus;
    const datadir_run_t *r = fp_pic_run();
    g_pic_no = r ? run_result_picture(r, &g_pic) : "This run cannot be read.";
    g_pic_gen++;
    g_pic_at[0] = 0;
    fp_show(FP_PIC, 0);
}
static void fp_pic_close(void) {
    run_result_free(&g_pic);
    if (g_pic_from == FP_ASK) { g_fp = FP_NONE; return; }  /* back to the title */
    if (g_pic_from == FP_ONE) fp_show_one(); else fp_show(g_pic_from == FP_FIN ? FP_FIN : FP_RUN, 0);
    g_fp_focus = g_pic_hand;
}
static void fp_pic_do(int b) {
    char msg[300] = "", name[80];
    size_t n = g_pic.n;
    g_pic_at[0] = 0;
    switch (b) {
    case FB_PIC: fp_pic_open(); break;
    case FB_PIC_COPY:
        if (fp_clip_own()) { fp_say("Copied. (test)", 0); break; }  /* TEST: the clipboard of whoever uses this computer stays as it is */
        if (so_copy_picture(g_pic.png, g_pic.n, g_pic.c.px, g_pic.c.w, g_pic.c.h)) fp_say("The picture could not be copied.", 1); else fp_say("Copied.", 0);
        break;
    case FB_PIC_FOLDER:
        if (run_result_store(fp_pic_run(), &g_pic)) { fp_say("The picture could not be saved.", 1); break; }
        snprintf(g_pic_at, sizeof g_pic_at, "%s", g_pic.path);  /* always: a window may open where nobody sees it (a handheld's game mode) */
#ifdef _WIN32
        for (char *p = g_pic_at; *p; p++) if (*p == '/') *p = '\\';  /* as the player knows it, and can paste it */
#endif
        if (test_getenv("FFD_TEST_NO_FOLDER") || so_show_file(g_pic.path)) fp_say("The folder could not be opened. Your picture is here:", 1); else fp_say("Saved in:", 0);
        break;
    case FB_PIC_SHARE:
        { char at[1400];
          if (run_result_share_file(fp_pic_run(), &g_pic, at, sizeof at) || so_share_picture(at)) fp_say("The picture could not be shared.", 1); else fp_say("", 0); }
        break;
    case FB_PIC_SAVE: {
        if (!g_host.run_file) break;
        run_result_name(fp_pic_run(), name, sizeof name);
        memset(g_held, 0, sizeof g_held);
        const int e = g_host.run_file(1, name, g_pic.png, &n, msg, sizeof msg);
        fp_say(!e ? "Saved." : e > 0 ? "" : msg, e < 0);  /* (the player has cancelled: nothing to say) */
        break;
    }
    default: break;
    }
}
static void fp_pic_entry(float y) { fp_button(FB_PIC, 500, y + 90, "Results", 28); }  /* on a run's page, left of its title */
static void fp_pic_path(float y) {  /* the whole path, on up to three lines, broken behind a folder where that works */
    char l[sizeof g_pic_at];
    const char *p = g_pic_at;
    for (int k = 0; *p && k < 3; k++, y += 30) {
        size_t n = 0, cut = 0;
        const int last = k == 2;
        while (p[n]) {
            size_t m = n + 1;
            while (((unsigned char)p[m] & 0xc0) == 0x80) m++;
            snprintf(l, sizeof l, "%.*s", (int)m, p);
            if (bp_text_width(l, 25) > 1060) break;
            n = m;
            if (p[n - 1] == '/' || p[n - 1] == '\\') cut = n;
        }
        if (p[n] && cut && !last) n = cut;
        snprintf(l, sizeof l, "%.*s%s", (int)n, p, last && p[n] ? "..." : "");
        bp_text(960, y, l, 25, FC_WHITE, 1);
        p += n;
    }
}
static void fp_pic_draw(void) {
    if (g_pic_no) {
        const float y = fp_window("Results of your run", 520);
        bp_text(960, y + 220, "There is no picture yet.", 36, FC_WHITE, 1);
        fp_wrap(y + 280, g_pic_no, 30, 38, FC_SOFT);
        fp_button(FB_BACK, 920, y + 450, "Back", 40);
        return;
    }
    const float y = fp_window("Results of your run", 968);
    bp_image(440, y + 140, 1040, 585, &g_pic.c, g_pic_gen);
    if (g_pic_at[0]) { bp_text(960, y + 764, g_fp_msg, 28, g_fp_bad ? FC_BAD : FC_GOOD, 1); fp_pic_path(y + 800); }
    else if (g_fp_msg[0]) fp_message(y + 790);
    else bp_text(960, y + 790, "Show your run to a friend: the code is in the picture.", 28, FC_SOFT, 1);
    int id[5], n = 0;
    const char *tx[5];
    const int ways = so_ways();
    if (ways & SO_COPY) { id[n] = FB_PIC_COPY; tx[n++] = "Copy"; }
    if (ways & SO_FOLDER) { id[n] = FB_PIC_FOLDER; tx[n++] = "Open folder"; }
    if (ways & SO_SHARE) { id[n] = FB_PIC_SHARE; tx[n++] = "Share"; }
    if (g_host.run_file) { id[n] = FB_PIC_SAVE; tx[n++] = "Save as..."; }
    id[n] = FB_BACK; tx[n++] = "Back";
    fp_buttons(id, tx, n, y + 916);
}
static void fp_pic_ask(void) {  /* once, on the title after the ending (rifts_title.c) */
    const float y = fp_window("You finished your run!", 520);
    bp_text(960, y + 214, "Do you want to see your results?", 36, FC_WHITE, 1);
    bp_text(960, y + 316, "You can look at them later too, in Dimensional Rifts.", 28, FC_SOFT, 1);  /* (in the run: its page; in the normal game: Completed runs) */
    static const int id[2] = {FB_PIC, FB_BACK};
    static const char *const tx[2] = {"Show results", "Not now"};
    fp_buttons(id, tx, 2, y + 450);
}
