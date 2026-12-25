/* Unit test of src/runtime/savelimit.c (tools/ci/host-checks.sh runs it): the rules of limited saving, every option against a second, plain account of them.
 *   cc -O1 -Wall -Werror -o savelimit-test tools/win/savelimit-test.c && ./savelimit-test */
#include "../../src/runtime/fourjob.c"
#include "../../src/runtime/savelimit.c"

static int g_fail, g_kept;
static sl_state_t g_file;
#define OK(c, name) do { if (c) printf("PASS %s\n", name); else { printf("FAIL %s\n", name); g_fail = 1; } } while (0)
static sl_state_t g_other;  /* what another window has written meanwhile (to_file_two) */
static int to_file(sl_state_t *s) { g_file = *s; g_kept++; return 0; }
static int to_file_two(sl_state_t *s) { sl_merge(s, &g_other); g_file = g_other = *s; g_kept++; return 0; }  /* as datadir_run_used: read again, the higher numbers, write */

int main(void) {
    fj_settings_t s;
    sl_state_t z = {{0}, 0}, q;
    char t[300];
    sl_start(NULL, NULL, NULL);
    OK(!sl_on() && sl_saves_left(3) == -1 && sl_may_save(SL_MENU, 3) && sl_quick_left() == -1 && sl_may_quick() && sl_quick_load() && !sl_over_ends() && sl_restore_ok(), "the normal game: nothing is limited");
    fj_defaults(&s);
    sl_start(&s, &z, to_file);
    for (int i = 0; i < 300; i++) { sl_saved(SL_MENU, i & 15); sl_quick_new(); sl_quick_load(); }
    OK(!sl_on() && !g_kept && sl_saves_left(3) == -1 && !sl_over_ends() && sl_restore_ok(), "a run without a limit: nothing is limited, nothing is written");

    int a = 1, n = 0;
    uint32_t x = 7;
    for (uint32_t sv = 0; sv <= 100; sv++) for (uint32_t f = 0; f < 4; f++) {  /* a random walk through the chapters, counted a second time by hand */
        fj_defaults(&s); s.saves = sv; s.savesper = f & 1; s.chapsave = f >> 1;
        sl_start(&s, &z, to_file);
        int used[16] = {0}, all = 0;
        for (int i = 0; i < 400; i++, n++) {
            x = x * 1103515245u + 12345u;
            const int who = (int)(x >> 16) % 8 ? SL_MENU : (int)(x >> 20) % 3, scn = i / 30 % 16, per = s.savesper && sv > 1;
            const int counted = sv && who != SL_ENDING && (who == SL_MENU || (f >> 1)), max = (int)sv - 1;
            const int may = !counted || (per ? all : used[scn]) < max;
            a = a && sl_may_save(who, scn) == may && sl_saves_left(scn) == (!sv ? -1 : max - (per ? all : used[scn]));
            if (!may) continue;
            sl_saved(who, scn);
            if (counted) { used[scn]++; all++; }
            if (i % 50 == 7) { q = g_file; sl_start(&s, counted || all ? &q : &z, to_file); }  /* the program closed and opened again */
        }
    }
    OK(a && n > 100000, "saves: none, 1 to 99, for each chapter or the whole run, the end of a chapter free or not, also after a new start");
    fj_defaults(&s); s.saves = 4;
    sl_start(&s, &z, to_file);
    for (int i = 0; i < 3; i++) sl_saved(SL_MENU, 3);
    a = !sl_may_save(SL_MENU, 3) && sl_may_save(SL_CHAPTER, 3) && sl_may_save(SL_ENDING, 12) && sl_saves_left(4) == 3;
    sl_saved(SL_MENU, 4);
    OK(a && !sl_saves_left(3) && sl_saves_left(4) == 2, "an old save of a chapter finds that chapter's count, not a new one");

    a = 1;
    for (uint32_t v = 0; v <= 100; v++) {
        fj_defaults(&s); s.quicksave = v;
        sl_start(&s, &z, to_file);
        const int max = v ? (int)v - 1 : 1000;
        a = a && sl_may_quick() == (v != 1);
        for (int round = 0; round < 2 && v != 1; round++) {
            sl_quick_new();
            int l = 0;
            while (l < 1000 && sl_quick_load()) { l++; if (v && l == 1) { q = g_file; sl_start(&s, &q, to_file); } }
            a = a && l == max && sl_quick_left() == (v ? 0 : -1);
        }
        if (v == 1) a = a && !sl_quick_load() && !sl_quick_left();
    }
    OK(a, "the Quick Save: off, or as many loads as chosen; a new one starts again; also after a new start");
    fj_defaults(&s); s.quicksave = 4;  /* three loads */
    sl_start(&s, &z, to_file);
    a = sl_quick_new() == 0;  /* (none before it) */
    sl_quick_load(); sl_quick_load();
    g_kept = 0;
    int had = sl_quick_new();
    a = a && had == 2 && sl_quick_left() == 3 && g_file.quick == 0 && g_kept == 1;
    sl_quick_back(had);  /* it could not be written */
    a = a && sl_quick_left() == 1 && g_file.quick == 2 && g_kept == 2;
    sl_quick_back(had); sl_quick_back(0); sl_quick_back(1);
    a = a && sl_quick_left() == 1 && g_kept == 2;
    for (int i = 0; i < 5; i++) { had = sl_quick_new(); sl_quick_back(had); }  /* trying again and again gives nothing */
    a = a && sl_quick_left() == 1 && g_file.quick == 2;
    had = sl_quick_new();  /* and one that is written */
    a = a && had == 2 && sl_quick_left() == 3 && g_file.quick == 0;
    sl_start(NULL, NULL, NULL);
    sl_quick_back(9);
    OK(a && sl_quick_new() == 0 && sl_quick_left() == -1, "a Quick Save that could not be written: the one before it keeps its used loads");
    {   /* two windows on one run: A and B each with their own numbers, one file */
        sl_state_t A = z, B = z, f = z;
        A.saves[2] = 3; A.saves[5] = 1; B.saves[2] = 1; B.saves[7] = 4;
        f = A; sl_merge(&B, &f);
        a = B.saves[2] == 3 && B.saves[5] == 1 && B.saves[7] == 4;
        A = z; B = z;
        A.made = 1; A.quick = 2;              /* A loaded Quick Save 1 twice; B made Quick Save 2 and has not loaded it */
        B.made = 2; B.quick = 0;
        f = A; sl_merge(&B, &f); a = a && B.made == 2 && B.quick == 0;   /* B writes: its new one stays new */
        f = B; sl_merge(&A, &f); a = a && A.made == 2 && A.quick == 0;   /* A writes after it: A's old count does not come back */
        A.quick = 1; f = A; B.quick = 2; sl_merge(&B, &f); a = a && B.quick == 2 && B.made == 2;  /* the same Quick Save: the higher count */
        f = B; sl_merge(&A, &f); a = a && A.quick == 2;
        OK(a, "two windows: the higher numbers of saves; of the Quick Save the newer one, of the same one the higher count");
        /* the same through the whole path: window A keeps writing its own numbers, B's are in the file meanwhile */
        fj_defaults(&s); s.saves = 10; s.quicksave = 4;
        g_other = z;
        sl_start(&s, &z, to_file_two);
        sl_saved(SL_MENU, 3);                                   /* A: one save */
        g_other.saves[3] = 5; g_other.saves[4] = 2;             /* B: five in chapter 3, two in chapter 4 */
        sl_saved(SL_MENU, 4);                                   /* A: one in chapter 4; its write reads B's */
        a = g_file.saves[3] == 5 && g_file.saves[4] == 2 && sl_saves_left(3) == 4 && sl_saves_left(4) == 7;
        sl_quick_new(); sl_quick_load();                        /* A: Quick Save 1, loaded once */
        a = a && g_file.made == 1 && g_file.quick == 1;
        g_other.made = 2; g_other.quick = 0;                    /* B: a new Quick Save */
        sl_quick_load();                                        /* A loads (B's one, it is the one in the file): its count */
        a = a && g_file.made == 2 && g_file.quick == 0 && sl_quick_left() == 3;
        sl_quick_load();
        a = a && g_file.made == 2 && g_file.quick == 1 && sl_quick_left() == 2;
        g_other.quick = 3;                                      /* B has loaded it three times: none left for A either, once A writes */
        sl_saved(SL_MENU, 0);
        a = a && sl_quick_left() == 0 && !sl_quick_load();
        OK(a, "two windows, the whole way: nothing another window counted is put back");
    }
    a = 1;
    for (int f = 0; f < 8; f++) {
        fj_defaults(&s); s.saves = f & 1; s.quicksave = f >> 1 & 1; s.gameover = f >> 2; sl_start(&s, &z, NULL);
        a = a && sl_on() == ((f & 3) != 0) && sl_over_ends() == ((f & 3) && !(f >> 2)) && sl_restore_ok();
    }
    fj_defaults(&s); s.restore = 1; sl_start(&s, &z, NULL);
    OK(a && !sl_restore_ok() && !sl_on(), "after a Game Over the last map is gone or not; a locked backup alone limits nothing else");

    q = z; q.saves[0] = 1; q.saves[3] = 99; q.saves[15] = 7; q.quick = 12;
    sl_text(&q, t, sizeof t);
    a = !strcmp(t, "saves_used=0:1,3:99,15:7\nquick_used=12\n");
    sl_state_t r = z;
    sl_line("saves_used", "0:1,3:99,15:7", &r); sl_line("quick_used", "12", &r); sl_line("code", "x", &r);
    a = a && !memcmp(&q, &r, sizeof q);
    q.made = 300; q.quick = 0; sl_text(&q, t, sizeof t);  /* (a new Quick Save that was not loaded yet: only its number) */
    a = a && !strcmp(t, "saves_used=0:1,3:99,15:7\nquick_made=300\n");
    r = z; sl_line("quick_made", "300", &r); a = a && r.made == 300 && !r.quick;
    r = z; sl_line("quick_made", "x", &r); a = a && r.made == 0xffff;
    r = z; sl_line("quick_made", "70000", &r); a = a && r.made == 0xffff;
    sl_text(&z, t, sizeof t); a = a && !t[0];
    memset(&q, 255, sizeof q); sl_text(&q, t, sizeof t); a = a && strlen(t) < 150 && strchr(t, 'q') && t[strlen(t) - 1] == '\n';
    static const char *const bad[] = {"x", "3", "3:", ":3", "16:1", "-1:2", "3:-2", "3:1;4:1", "3:1,x"};
    for (int i = 0; i < 9; i++) { r = z; sl_line("saves_used", bad[i], &r); a = a && r.saves[0] == 255 && r.saves[15] == 255; r = z; sl_line("quick_used", bad[i], &r); if (i != 1) a = a && r.quick == 255; }
    OK(a, "the lines of run.txt; a damaged one means: all used");
    {   /* what is left, as the player reads it */
        sl_state_t u = {{0}, 0}; char o[120]; int b = 1;
        fj_defaults(&s); b = b && !sl_left_text(&s, &u, 2, o, sizeof o); sl_start(&s, &u, NULL); b = b && !sl_menu_label(0x3c, 2, "Save", o, sizeof o);
        s.saves = 4; s.quicksave = 3; u.saves[2] = 1; u.quick = 1; sl_start(&s, &u, NULL);
        b = b && sl_left_text(&s, &u, 2, o, sizeof o) && !strcmp(o, "Saves left: 2 in this chapter. Quick Save loads left: 1.");
        b = b && sl_left_text(&s, &u, -1, o, sizeof o) && !strcmp(o, "Quick Save loads left: 1.");
        b = b && sl_menu_label(0x3c, 2, "Save", o, sizeof o) && !strcmp(o, "Save (2 left)") && sl_menu_label(0x3c, 3, "Save", o, sizeof o) && !strcmp(o, "Save (3 left)");
        b = b && sl_menu_label(0x3b, 2, "Quick Save", o, sizeof o) && !strcmp(o, "Quick Save (1 load)") && sl_menu_label(0x3c, 2, "Guardar", o, sizeof o) && !strcmp(o, "Guardar (2)");
        b = b && !sl_menu_label(0x3a, 2, "Config", o, sizeof o);
        s.savesper = 1; s.quicksave = 1; sl_start(&s, &u, NULL); b = b && sl_left_text(&s, &u, -1, o, sizeof o) && !strcmp(o, "Saves left: 2.") && !sl_menu_label(0x3b, 2, "Quick Save", o, sizeof o);
        s.saves = 1; sl_start(&s, &u, NULL); b = b && !sl_left_text(&s, &u, 2, o, sizeof o) && !sl_menu_label(0x3c, 2, "Save", o, sizeof o);
        s.saves = 2; s.quicksave = 2; s.savesper = 0; b = b && sl_left_text(&s, &u, 2, o, sizeof o) && !strcmp(o, "No saves left in this chapter. No Quick Save loads left.");
        s.savesper = 1; b = b && sl_left_text(&s, &u, -1, o, sizeof o) && !strcmp(o, "No saves left in this run. No Quick Save loads left.");
        OK(b, "what is left: the text of a run and the main menu's labels");
    }
    {   /* what is used, for the run's picture */
        sl_state_t u = {{0}, 0}; char o[24]; int b = 1;
        u.saves[2] = 1; u.saves[3] = 2; u.saves[7] = 255;
        fj_defaults(&s); b = b && !sl_used_text(&s, &u, 2, o, sizeof o) && !o[0];
        s.saves = 1; b = b && !sl_used_text(&s, &u, 2, o, sizeof o);  /* no saves at all: the options say it */
        s.saves = 4; b = b && sl_used_text(&s, &u, 2, o, sizeof o) == 2 && !strcmp(o, "1 of 3") && sl_used_text(&s, &u, 7, o, sizeof o) == 2 && !strcmp(o, "3 of 3");
        b = b && sl_used_text(&s, &u, -1, o, sizeof o) == 1 && !strcmp(o, "6");
        u.saves[7] = 0; s.savesper = 1; s.saves = 10; b = b && sl_used_text(&s, &u, 2, o, sizeof o) == 1 && !strcmp(o, "3 of 9") && sl_used_text(&s, &u, -1, o, sizeof o) == 1 && !strcmp(o, "3 of 9");
        u.saves[0] = 255; b = b && sl_used_text(&s, &u, -1, o, sizeof o) == 1 && !strcmp(o, "9 of 9");
        OK(b, "what is used: of the run, of a chapter, of a finished run");
    }
    puts(g_fail ? "FAILED" : "all passed");
    return g_fail;
}
