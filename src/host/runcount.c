/* See runcount.h. */
#include "runcount.h"
#include "../runtime/rewards.h"  /* BATTLE_* */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int number(const char *v, int most, int *o) {  /* digits only, nothing after them */
    const size_t n = strlen(v);
    if (!n || n > 7 || strspn(v, "0123456789") != n || atoi(v) > most) return 0;
    *o = atoi(v);
    return 1;
}
int rc_stamp_ok(const char *s) {
    static const char f[] = "0000-00-00 00:00";
    if (strlen(s) != sizeof f - 1) return 0;
    for (size_t i = 0; f[i]; i++) if (f[i] == '0' ? s[i] < '0' || s[i] > '9' : s[i] != f[i]) return 0;
    const int m = atoi(s + 5), d = atoi(s + 8);
    return m >= 1 && m <= 12 && d >= 1 && d <= 31;
}
static int party(const char *v, run_count_t *c) {
    uint8_t job[RC_HEROES], level[RC_HEROES];
    for (int i = 0; i < RC_HEROES; i++) {
        int x[2];
        for (int k = 0; k < 2; k++) {
            char d[4] = "";
            const size_t n = strspn(v, "0123456789");
            if (!n || n > 3) return 0;
            memcpy(d, v, n);
            x[k] = atoi(d);
            v += n;
            if (*v != (k ? i < RC_HEROES - 1 ? ',' : 0 : ':')) return 0;
            v += *v != 0;
        }
        if (x[0] > RC_JOBS || x[1] > 255 || !x[0] != !x[1]) return 0;
        job[i] = (uint8_t)x[0]; level[i] = (uint8_t)x[1];
    }
    memcpy(c->job, job, sizeof job);
    memcpy(c->level, level, sizeof level);
    return 1;
}
int rc_line(const char *key, const char *v, run_count_t *c) {
    if (!strcmp(key, "won")) c->counted |= number(v, RC_MOST, &c->won);
    else if (!strcmp(key, "over")) number(v, RC_MOST, &c->over);
    else if (!strcmp(key, "since")) { const size_t n = strlen(v); if (n && n < sizeof c->since && (strspn(v, "0123456789.") == n || !strcmp(v, "dev"))) memcpy(c->since, v, n + 1); }
    else if (!strcmp(key, "finished")) { if (rc_stamp_ok(v)) memcpy(c->day, v, 17); }
    else if (!strcmp(key, "finished_play")) number(v, RC_MOST, &c->play);
    else if (!strcmp(key, "finished_party")) party(v, c);
    else return 0;
    return 1;
}
int rc_text(const run_count_t *c, char *t, size_t n) {
    char since[32] = "", end[160] = "";
    if (n) t[0] = 0;
    if (!c->counted) return 0;
    if (c->since[0]) snprintf(since, sizeof since, "since=%s\n", c->since);
    if (c->day[0]) {
        int k = snprintf(end, sizeof end, "finished=%s\nfinished_play=%d\nfinished_party=", c->day, c->play);
        for (int i = 0; i < RC_HEROES; i++) k += snprintf(end + k, sizeof end - (size_t)k, "%d:%d%s", c->job[i], c->level[i], i < RC_HEROES - 1 ? "," : "\n");
    }
    return snprintf(t, n, "won=%d\nover=%d\n%s%s", c->won, c->over, since, end);
}
int rc_open(run_count_t *c, const char *version, int played) {
    if (c->counted) return 0;
    c->counted = 1;
    if (played) snprintf(c->since, sizeof c->since, "%s", version);
    return 1;
}
int rc_battle(run_count_t *c, unsigned result, int next) {
    int *const n = result & BATTLE_WON ? &c->won : result & BATTLE_LOST && next != BATTLE_NEXT_FIELD ? &c->over : NULL;
    if (!n || !c->counted || c->day[0] || *n >= RC_MOST) return 0;
    ++*n;
    return 1;
}
int rc_finish(run_count_t *c, const char *day, int play, const uint8_t job[RC_HEROES], const uint8_t level[RC_HEROES]) {
    if (!c->counted || c->day[0] || !rc_stamp_ok(day)) return 0;
    memcpy(c->day, day, 17);
    c->play = play < 0 ? 0 : play > RC_MOST ? RC_MOST : play;
    for (int i = 0; i < RC_HEROES; i++) {
        const int there = job[i] >= 1 && job[i] <= RC_JOBS && level[i];
        c->job[i] = there ? job[i] : 0;
        c->level[i] = there ? level[i] : 0;
    }
    return 1;
}
int rc_merge(run_count_t *c, const run_count_t *f) {
    int ch = 0;
    if (f->counted && !c->counted) { c->counted = 1; memcpy(c->since, f->since, sizeof c->since); ch = 1; }
    if (f->won > c->won) { c->won = f->won; ch = 1; }
    if (f->over > c->over) { c->over = f->over; ch = 1; }
    if (f->day[0] && !c->day[0]) { memcpy(c->day, f->day, sizeof c->day); c->play = f->play; memcpy(c->job, f->job, sizeof c->job); memcpy(c->level, f->level, sizeof c->level); ch = 1; }
    return ch;
}
int rc_ending(int *was, int now) {
    const int yes = *was == 0 && now == 1;
    *was = now;
    return yes;
}
void rc_number(int v, int least, char *o, size_t n) {
    if (v >= 1000000) snprintf(o, n, "%d,%03d,%03d%s", v / 1000000, v / 1000 % 1000, v % 1000, least ? "+" : "");
    else if (v >= 1000) snprintf(o, n, "%d,%03d%s", v / 1000, v % 1000, least ? "+" : "");
    else snprintf(o, n, "%d%s", v, least ? "+" : "");
}
void rc_day(const char *s, char *o, size_t n) {
    static const char m[12][4] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    if (!rc_stamp_ok(s)) { snprintf(o, n, "?"); return; }
    snprintf(o, n, "%d %s %.4s", atoi(s + 8), m[atoi(s + 5) - 1], s);
}
void rc_time(int t, char *o, size_t n) {
    if (t < 0) t = 0;
    if (t >= 3600) snprintf(o, n, "%dh %02dm", t / 3600, t / 60 % 60);
    else snprintf(o, n, "%dm", t / 60);
}
