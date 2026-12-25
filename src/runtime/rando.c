/* rando.h: the light randomizer. Three layers as in the reference: world (what the pack holds), placement (choices), patches. */
#include "rando.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* limits: far above the real data (15 chapters, 65 files, 1,117 chests, 190 shops, 640 items); more = not this game */
#define MAX_FILES 256
#define MAX_CHESTS 8192
#define MAX_SHOPS 1024
#define MAX_RECORDS 1024
#define MAX_WRITERS 2048    /* script lines that open or close a chest from outside */
#define NGROUP 16            /* scenarios in boot_data section 0 */
#define ANY_GROUP 0xffff
#define MAX_STOCK 122        /* a script line has at most 255 bytes: 10 + 2 x 122 */
#define MAX_DEAL 4096        /* entries of one chapter's shops */
#define BODY 54              /* bytes of an item / magic record after its two names */
#define JOB 126              /* .. of a job record */
#define MON 64               /* .. of a monster record after its name */
#define MAX_JOBS 64
#define MAX_BOXES 256
#define MAX_GIFTS 64
#define MAX_FORMS 1024       /* monster groups of one chapter */
#define MAX_ENC 16384        /* lines of all the maps' tables of random fights */
#define KNOWN 0x620293c96f80e903ull  /* world_digest of the 1.2.0 and 1.1.3 data (the same) */

static const uint8_t k_scn[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 14, 15};  /* the chapters with maps */
#define NSCN ((int)sizeof k_scn)

typedef struct { uint32_t map, off[3], val[3], flag, monster, regs; uint16_t file, ev, line; uint8_t scn, plain; } chest_t;  /* off / val: item, count, gil; regs: of register 0's
    value when all 15 stand in line, else 0; plain: a treasure box without a monster (every register of MONSTER is 0) */
enum { NMON = 7, NHELD = NMON + 3 };
static const uint8_t k_monster[NHELD] = {0, 1, 2, 4, 5, 7, 14, 8, 9, 10};  /* what a monster chest is: group, background (2), music (2), fight, monster box; then the prize */
typedef struct { uint32_t off[NHELD], val[NHELD], flag; uint16_t file; uint8_t scn; } box_t;
typedef struct { uint32_t map, off; uint16_t file, ev, line, id[MAX_STOCK]; uint8_t scn, type, n; } shop_t;    /* off: of id[0] */
typedef struct { uint32_t off, price; uint8_t cat; } rec_t;  /* off: of the price */
typedef struct { uint32_t off; uint8_t b[JOB]; } job_t;
typedef struct { uint32_t off; uint8_t there, random, b[MON]; } mon_t;  /* random: in a group that attacks on the way */
typedef struct { uint8_t ok, level, used, stays, known, early; } form_t;      /* ok: no battle script, monsters known; stays: a monster carries what must not move; level: of the strongest; used: in a map's table; early: of a map before the first jobs */
typedef struct { uint32_t off, map; uint16_t file, form; uint8_t scn; } enc_t;
typedef struct { uint32_t off; uint16_t file; uint8_t job; } gift_t;  /* a line of the story that gives a job of one side (9 .. 18); off: of the job's number */
/* bosses that may trade places (docs/decomp/rando/boss-swap.md on the decomp branch): alone in the fight, nothing scripted, in no random group */
enum { NBOSS = 37, B_SUMMON = 1, B_END = 2, B_KIND = 3, B_FIXED = 4 };  /* its fight is for a summon; one of the last chapter's four; an attack that no level changes */
static const struct { uint16_t id; uint8_t w, h, kind; struct { uint8_t scn; uint16_t form; } at[3]; } k_boss[NBOSS] = {  /* w, h: of its picture; at: its places, {0, 0} = none */
    {145, 84, 116, 0, {{3, 180}, {0, 0}, {0, 0}}}, {148, 92, 108, 0, {{3, 183}, {0, 0}, {0, 0}}}, {149, 112, 144, 0, {{3, 184}, {0, 0}, {0, 0}}},
    {136, 108, 152, 0, {{3, 100}, {3, 116}, {3, 117}}}, {102, 104, 128, 5, {{1, 94}, {2, 94}, {0, 0}}}, {134, 108, 108, 1, {{3, 83}, {0, 0}, {0, 0}}},
    {144, 128, 108, 0, {{3, 159}, {0, 0}, {0, 0}}}, {172, 144, 136, 0, {{4, 150}, {0, 0}, {0, 0}}}, {184, 106, 102, 1, {{4, 118}, {0, 0}, {0, 0}}},
    {193, 116, 120, 0, {{4, 147}, {0, 0}, {0, 0}}}, {248, 158, 104, 1, {{5, 147}, {0, 0}, {0, 0}}}, {194, 112, 132, 0, {{4, 148}, {0, 0}, {0, 0}}},
    {257, 152, 184, 4, {{5, 202}, {0, 0}, {0, 0}}}, {301, 108, 100, 0, {{6, 213}, {0, 0}, {0, 0}}}, {356, 176, 144, 5, {{7, 156}, {0, 0}, {0, 0}}},
    {396, 140, 170, 0, {{8, 150}, {0, 0}, {0, 0}}}, {397, 108, 104, 0, {{8, 155}, {0, 0}, {0, 0}}}, {398, 152, 184, 0, {{8, 156}, {0, 0}, {0, 0}}},
    {399, 140, 164, 0, {{8, 157}, {0, 0}, {0, 0}}}, {453, 152, 156, 5, {{9, 184}, {0, 0}, {0, 0}}}, {492, 140, 172, 0, {{10, 127}, {0, 0}, {0, 0}}},
    {474, 176, 197, 1, {{10, 96}, {0, 0}, {0, 0}}}, {92, 118, 142, 0, {{0, 189}, {0, 0}, {0, 0}}}, {372, 160, 132, 0, {{7, 158}, {0, 0}, {0, 0}}},
    {421, 156, 156, 4, {{8, 160}, {0, 0}, {0, 0}}}, {509, 248, 212, 0, {{11, 10}, {0, 0}, {0, 0}}}, {510, 228, 198, 0, {{11, 11}, {0, 0}, {0, 0}}},
    {511, 200, 206, 4, {{11, 12}, {0, 0}, {0, 0}}}, {539, 100, 128, 0, {{11, 25}, {0, 0}, {0, 0}}}, {459, 152, 140, 0, {{9, 210}, {0, 0}, {0, 0}}},
    {512, 152, 228, 0, {{11, 13}, {0, 0}, {0, 0}}}, {513, 200, 212, 0, {{11, 14}, {0, 0}, {0, 0}}}, {516, 176, 240, 1, {{12, 23}, {0, 0}, {0, 0}}},
    {580, 184, 152, 2, {{12, 15}, {0, 0}, {0, 0}}}, {581, 172, 188, 6, {{12, 16}, {0, 0}, {0, 0}}}, {582, 172, 192, 2, {{12, 17}, {0, 0}, {0, 0}}},
    {583, 180, 188, 6, {{12, 18}, {0, 0}, {0, 0}}}};
/* how hard each of them hits after the level's own rule: measured, damage to a party per time (boss-swap.md 5b on the decomp branch). Part of the frozen rules:
 * a change needs a new version number */
static const uint16_t k_boss_hit[NBOSS] = {808, 865, 1154, 954, 228, 187, 627, 431, 308, 183, 576, 299, 262, 781, 635, 925, 755, 1018, 802, 1111, 1192, 858, 1827, 1199, 1651, 1186, 988, 1068, 775, 1388, 1438, 1148, 1201, 980, 1052, 1592, 1572};
/* single pairs (place, boss) that measured badly: Titan and Styx are too weak there (most of their damage follows no number); the five others were never won by the
 * party that beats the place's own boss, nor by one five levels higher */
static const uint16_t k_boss_never[][2] = {{184, 134}, {512, 399}, {397, 396}, {397, 474}, {397, 301}, {398, 396}, {539, 516}};
typedef struct { uint32_t off; uint16_t id, x, y; } place_t;  /* of a group's first row: u16 id, x, y */
typedef struct { uint16_t group, flag; } writer_t;           /* group: of the flag, ANY_GROUP = not known */

struct rando_world {
    char file[MAX_FILES][24];
    int nfile, nchest, nshop, nitem, nmagic, nwriter;
    uint8_t group[NGROUP];  /* the flag group a chapter starts with */
    writer_t writer[MAX_WRITERS];
    chest_t *chest;
    shop_t *shop;
    rec_t item[MAX_RECORDS], magic[MAX_RECORDS];
    int njob, nmon, nenc, nbox, ngift;
    gift_t gift[MAX_GIFTS];
    place_t place[NBOSS][3];
    uint8_t bosses;  /* 1 = all of k_boss are there (not in made-up test files) */
    box_t box[MAX_BOXES];
    job_t job[MAX_JOBS];
    mon_t mon[MAX_RECORDS];
    form_t form[NGROUP][MAX_FORMS];
    enc_t *enc;
};

/* ------------------------------------------------------------------ the world */

/* a cursor over one file: every read is checked; after the first read outside, bad stays set and reads give 0 */
typedef struct { const uint8_t *b; size_t len, at; int bad; } cur_t;
static uint32_t get(cur_t *c, unsigned n) {
    uint32_t v = 0;
    if (c->bad || n > 4 || c->len - c->at < n) { c->bad = 1; return 0; }
    while (n--) v = v << 8 | c->b[c->at++];
    return v;
}
static const uint8_t *take(cur_t *c, size_t n) {
    if (c->bad || c->len - c->at < n) { c->bad = 1; return NULL; }
    c->at += n;
    return c->b + c->at - n;
}
static uint32_t be16(const uint8_t *p) { return (uint32_t)p[0] << 8 | p[1]; }
static uint32_t be32(const uint8_t *p) { return be16(p) << 16 | be16(p + 2); }
static uint32_t le32(const uint8_t *p) { return (uint32_t)p[3] << 24 | (uint32_t)p[2] << 16 | (uint32_t)p[1] << 8 | p[0]; }

static int read_records(cur_t c, unsigned price_at, rec_t *r, int *n, size_t *end) {
    uint32_t cnt = get(&c, 2);
    if (c.bad || !cnt || cnt > MAX_RECORDS) return -1;
    for (uint32_t i = 0; i < cnt; i++) {
        for (int k = 0; k < 2; k++) take(&c, get(&c, 1));  /* two names */
        const uint8_t *b = take(&c, BODY);
        if (!b) return -1;
        r[i] = (rec_t){(uint32_t)(b - c.b) + price_at, be32(b + price_at), b[0]};
    }
    *n = (int)cnt; *end = c.at;
    return 0;
}
static int read_boot(rando_world *w, const uint8_t *b, size_t len) {
    if (len < 4 + 16 * 4) return -1;
    uint32_t scen = le32(b + 4), magic = le32(b + 4 + 4 * 1), item = le32(b + 4 + 4 * 4);
    if (scen > len || magic > len || item > len) return -1;
    cur_t c = {b, len, scen, 0};
    if (get(&c, 2) != NGROUP) return -1;
    for (int i = 0; i < NGROUP; i++) {  /* four texts, then 64 bytes */
        for (int k = 0; k < 4; k++) take(&c, get(&c, 1));
        const uint8_t *r = take(&c, 64);
        if (!r) return -1;
        w->group[i] = r[7];
    }
    uint32_t jobs = le32(b + 4 + 4 * 5), mons = le32(b + 4 + 4 * 8);
    if (jobs > len || mons > len) return -1;
    c = (cur_t){b, len, jobs, 0};
    uint32_t n = get(&c, 2);
    if (c.bad || n < 19 || n > MAX_JOBS) return -1;
    w->njob = (int)n;
    for (uint32_t i = 0; i < n; i++) {
        for (int k = 0; k < 2; k++) take(&c, get(&c, 1));
        const uint8_t *r = take(&c, JOB);
        if (!r) return -1;
        w->job[i].off = (uint32_t)(r - b);
        memcpy(w->job[i].b, r, JOB);
    }
    const size_t jend = c.at;
    c = (cur_t){b, len, mons, 0};
    n = get(&c, 2);
    if (c.bad || n > MAX_RECORDS) return -1;
    w->nmon = (int)n;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t l = get(&c, 1);
        if (l == 0xff) continue;  /* no such monster */
        take(&c, l);
        const uint8_t *r = take(&c, MON);
        if (!r) return -1;
        w->mon[i].there = 1; w->mon[i].off = (uint32_t)(r - b);
        memcpy(w->mon[i].b, r, MON);
        if (be16(r + 48) >= MAX_RECORDS || be16(r + 51) >= MAX_RECORDS || be16(r + 54) >= MAX_RECORDS) return -1;
    }
    const size_t oend = c.at;
    size_t iend, mend;
    if (read_records((cur_t){b, len, item, 0}, 1, w->item, &w->nitem, &iend)
        || read_records((cur_t){b, len, magic, 0}, 2, w->magic, &w->nmagic, &mend)) return -1;
    const size_t from[4] = {magic, item, jobs, mons}, to[4] = {mend, iend, jend, oend};
    for (int i = 0; i < 4; i++) for (int k = 0; k < i; k++) if (from[i] < to[k] && from[k] < to[i]) return -1;  /* tables on top of each other: a damaged offset */
    return 0;
}

/* form.bin: u32 LE count and places of its parts, one per chapter: u16 places per group (0 = none); a group: flag, u16 battle script, monster count, 7 bytes each
 * with the monster's id first */
static int read_forms(rando_world *w, const uint8_t *b, size_t len) {
    if (len < 4 + 4 * NGROUP || le32(b) != NGROUP) return -1;
    for (int s = 0; s < NGROUP; s++) {
        const uint32_t at = le32(b + 4 + 4 * s), end = s + 1 < NGROUP ? le32(b + 8 + 4 * s) : (uint32_t)len;
        if (at > end || end > len || end - at < 2) return -1;
        const uint8_t *p = b + at;
        const uint32_t size = end - at, n = be16(p) / 2;
        if (n > MAX_FORMS || 2 * n > size) return -1;
        for (uint32_t i = 0; i < n; i++) {
            uint32_t x = be16(p + 2 * i);
            if (!x) continue;
            if (x + 4 > size || x + 4 + 7 * (uint32_t)p[x + 3] > size) return -1;
            form_t *f = &w->form[s][i];
            f->known = p[x + 3] != 0;
            f->ok = !be16(p + x + 1) && p[x + 3];
            for (int k = 0; k < p[x + 3]; k++) {
                uint32_t m = be16(p + x + 4 + 7 * k);
                if (m >= (uint32_t)w->nmon || !w->mon[m].there) { f->ok = f->known = 0; continue; }
                if (w->mon[m].b[0] > f->level) f->level = w->mon[m].b[0];
            }
            for (int k = 0; k < NBOSS; k++) for (int q = 0; q < 3; q++)
                if (k_boss[k].at[q].form == i && k_boss[k].at[q].scn == s && p[x + 3] == 1)
                    w->place[k][q] = (place_t){at + x + 4, (uint16_t)be16(p + x + 4), (uint16_t)be16(p + x + 6), (uint16_t)be16(p + x + 8)};
        }
    }
    return 0;
}
static int counted(uint32_t i) { return (i >= 437 && i <= 439) || (i >= 442 && i <= 446); }  /* memories, fangs, Mog coins */
static int may_trade(const rando_world *w, uint32_t i) {  /* loot: nothing scripts count (462 Cactuar Needle: a quest of chapter 7), nothing without a price */
    return !i || (i < (uint32_t)w->nitem && !counted(i) && i != 462 && w->item[i].price);
}
static void random_monsters(rando_world *w, const uint8_t *b) {  /* after the maps: whose groups are in a table (b: read_forms has checked it) */
    for (int i = 0; i < w->nenc; i++)
        if (w->enc[i].form < MAX_FORMS) {
            form_t *f = &w->form[w->enc[i].scn][w->enc[i].form];
            f->used = 1;
            f->early |= w->enc[i].scn == 0 && w->enc[i].map < 2020 && w->enc[i].map != 450;  /* the Prologue up to the cave of the crystals; 450: a place of much later */
        }
    for (int s = 0; s < NGROUP; s++) {
        const uint8_t *p = b + le32(b + 4 + 4 * s);
        for (int i = 0; i < MAX_FORMS; i++)
            if (w->form[s][i].ok && w->form[s][i].used)
                for (int k = 0, x = (int)be16(p + 2 * i); k < p[x + 3]; k++) {
                    mon_t *m = &w->mon[be16(p + x + 4 + 7 * k)];
                    m->random = 1;
                    if (!may_trade(w, be16(m->b + 48)) || !may_trade(w, be16(m->b + 51)) || !may_trade(w, be16(m->b + 54))) w->form[s][i].stays = 1;
                }
    }
}
/* the end of a map's first part: its table of random fights: count, then 7 bytes each: u16 group, weight, place */
static int read_encounters(rando_world *w, int scn, int file, uint32_t map, const uint8_t *b, size_t len, uint32_t base) {
    if (len < 26) return -1;
    const size_t end = (size_t)be32(b) + 4, area = (size_t)be16(b + 8) * be16(b + 10);
    size_t p = 26 + 7 * (size_t)b[25];
    if (end > len || p > end) return -1;
    for (int i = 0; i < b[25]; i++) {
        const uint8_t *l = b + 26 + 7 * i;
        if (l[0]) p += area * (size_t)(2 + (l[1] != 0) + (l[2] != 0));
    }
    p += 24;
    if (p + 1 > end || p + 1 + 7 * (size_t)b[p] != end || w->nenc + b[p] > MAX_ENC) return -1;
    for (int i = 0; i < b[p]; i++) w->enc[w->nenc++] = (enc_t){base + (uint32_t)p + 1 + 7 * (uint32_t)i, map, (uint16_t)file, (uint16_t)be16(b + p + 1 + 7 * i), (uint8_t)scn};
    return 0;
}

/* a chest = VAR_LIST (0x6b, type 2: count, then pairs of word register, long value) with all the registers the chest event uses, and CALL event 259
 * line 0 as the very next line. l, prev: script lines, first byte = opcode */
static int read_chest(rando_world *w, int scn, int file, uint32_t map, uint32_t ev, uint32_t line, const uint8_t *prev, size_t plen, uint32_t poff) {
    static const uint8_t reg[5] = {8, 9, 10, 12, 14};
    if (plen < 3 || prev[1] != 2) return 0;
    uint32_t at[5] = {0};
    for (unsigned k = 0; k < prev[2]; k++) {
        size_t o = 3 + 6 * (size_t)k;
        if (o + 6 > plen) return -1;
        for (int i = 0; i < 5; i++) if (be16(prev + o) == reg[i]) at[i] = (uint32_t)o + 2;
    }
    for (int i = 0; i < 5; i++) if (!at[i]) return 0;
    if (w->nchest == MAX_CHESTS) return -1;
    chest_t *c = &w->chest[w->nchest++];
    *c = (chest_t){.map = map, .flag = be32(prev + at[3]), .monster = be32(prev + at[4]), .file = (uint16_t)file, .ev = (uint16_t)ev,
                   .line = (uint16_t)line, .scn = (uint8_t)scn};
    for (int i = 0; i < 3; i++) { c->off[i] = poff + at[i]; c->val[i] = be32(prev + at[i]); }
    int line_up = prev[2] >= 15;
    for (unsigned k = 0; k < 15 && line_up; k++) line_up = be16(prev + 3 + 6 * k) == k;
    if (line_up) {
        c->regs = poff + 5;
        c->plain = be32(prev + 5 + 6 * 13) == 1;
        for (int i = 0; i < NMON; i++) if (be32(prev + 5 + 6 * k_monster[i])) c->plain = 0;
    }
    return c->val[1] && c->val[0] >= (uint32_t)w->nitem ? -1 : 0;
}
/* a monster chest: the same VAR_LIST with register 14 = 1 and a group of monsters in register 0; its CALL follows a few lines later (music) */
static int read_box(rando_world *w, int scn, int file, const uint8_t *l, size_t len, uint32_t off) {
    uint32_t at[NHELD + 1] = {0};
    if (len < 3 || l[1] != 2) return 0;
    for (unsigned k = 0; k < l[2]; k++) {
        size_t o = 3 + 6 * (size_t)k;
        if (o + 6 > len) return 0;  /* (read_chest refuses it where it matters) */
        for (int i = 0; i <= NHELD; i++) if (be16(l + o) == (i < NHELD ? k_monster[i] : 12)) at[i] = (uint32_t)o + 2;
    }
    for (int i = 0; i <= NHELD; i++) if (!at[i]) return 0;
    if (be32(l + at[6]) != 1) return 0;
    if (w->nbox == MAX_BOXES) return -1;
    box_t *b = &w->box[w->nbox++];
    *b = (box_t){.flag = be32(l + at[NHELD]), .file = (uint16_t)file, .scn = (uint8_t)scn};
    for (int i = 0; i < NHELD; i++) { b->off[i] = off + at[i]; b->val[i] = be32(l + at[i]); }
    return 0;
}
static int read_shop(rando_world *w, int scn, int file, uint32_t map, uint32_t ev, uint32_t line, const uint8_t *l, size_t len, uint32_t off) {
    if (len < 10 || len < 10 + 2 * (size_t)l[9] || l[9] > MAX_STOCK || l[1] > 1 || w->nshop == MAX_SHOPS) return -1;
    shop_t *s = &w->shop[w->nshop++];
    *s = (shop_t){.map = map, .off = off + 10, .file = (uint16_t)file, .ev = (uint16_t)ev, .line = (uint16_t)line,
                  .scn = (uint8_t)scn, .type = l[1], .n = l[9]};
    for (int i = 0; i < s->n; i++)
        if ((s->id[i] = (uint16_t)be16(l + 10 + 2 * i)) >= (l[1] ? w->nmagic : w->nitem)) return -1;
    return 0;
}
/* who else opens or closes a chest: a FLAG line (0x04) on a chest flag (type 3) with a direct index. *g = the flag group in force: VARIABLE (0x03)
 * var5[2] = a number changes it for the lines after it, 0xff = back to the chapter's own; anything but a number: not known */
static int read_flag(rando_world *w, int scn, const uint8_t *l, size_t len, uint32_t *g) {
    if (l[0] == 3 && len >= 7 && be16(l + 3) == 5 && be16(l + 5) == 2) {
        if (len < 17) return -1;
        *g = !l[2] && !be16(l + 7) && (l[1] == 9 || l[1] == 10) ? be32(l + 13) : ANY_GROUP;
        if (*g == 0xff) *g = w->group[scn];
        if (*g > ANY_GROUP) return -1;
    }
    if (l[0] != 4) return 0;
    if (len < 6) return -1;
    if (l[1] & 3 || be16(l + 2) != 3) return 0;
    if (w->nwriter == MAX_WRITERS) return -1;
    w->writer[w->nwriter++] = (writer_t){(uint16_t)*g, (uint16_t)be16(l + 4)};
    return 0;
}
/* one map: u32 size of the text part, then the events: count; 0x3f header bytes (first word = id), word line count, lines with a length byte */
static int read_map(rando_world *w, int scn, int file, uint32_t map, const uint8_t *b, size_t len, uint32_t base) {
    cur_t c = {b, len, 0, 0};
    if (read_encounters(w, scn, file, map, b, len, base)) return -1;
    take(&c, get(&c, 4));
    uint32_t nev = get(&c, 1);
    for (uint32_t i = 0; i < nev && !c.bad; i++) {
        const uint8_t *h = take(&c, 0x3f), *prev = NULL;
        uint32_t nline = get(&c, 2);
        size_t plen = 0;
        uint32_t group = w->group[scn];
        for (uint32_t j = 0; j < nline && !c.bad; j++) {
            size_t n = get(&c, 1);
            const uint8_t *l = take(&c, n);
            if (!l) break;
            if (!n) { prev = NULL; continue; }
            static const uint8_t call[5] = {0x66, 1, 0, 1, 3};  /* CALL, no register, event 259 */
            if (!(map == 10000 && be16(h) == 259) && read_flag(w, scn, l, n, &group)) return -1;  /* (the chest event itself does not count) */
            if (l[0] == 0x4f && read_shop(w, scn, file, map, be16(h), j, l, n, base + (uint32_t)(l - b))) return -1;
            if (n >= 5 && !memcmp(l, call, 5) && prev && prev[0] == 0x6b
                && read_chest(w, scn, file, map, be16(h), j - 1, prev, plen, base + (uint32_t)(prev - b))) return -1;
            if (l[0] == 0x6d && n >= 4 && l[3] & 1 && l[2] >= 9 && l[2] <= 18) {
                if (w->ngift == MAX_GIFTS) return -1;
                w->gift[w->ngift++] = (gift_t){base + (uint32_t)(l - b) + 2, (uint16_t)file, l[2]};
            }
            if (l[0] == 0x6b && read_box(w, scn, file, l, n, base + (uint32_t)(l - b))) return -1;
            prev = l; plen = n;
        }
    }
    return c.bad ? -1 : 0;
}
/* mpkh<chapter>.dat: 4 bytes, the widths of the three numbers below, the group count; per group: map count, then map id and size of each map. The
 * maps of group g follow each other in mpk<chapter>_<g>.dat */
static int read_chapter(rando_world *w, const rando_files *f, int scn) {
    char name[24];
    size_t hl = 0;
    snprintf(name, sizeof name, "mpkh%d.dat", scn);
    uint8_t *h = f->read(f->u, name, &hl);
    if (!h) return -1;
    cur_t c = {h, hl, 0, 0};
    take(&c, 4);
    unsigned wn = get(&c, 1), wid = get(&c, 1), wsize = get(&c, 1), ng = get(&c, 1);
    int bad = !wn || !wid || !wsize;
    for (unsigned g = 0; g < ng && !bad && !c.bad; g++) {
        size_t len = 0, at = 0;
        if (w->nfile == MAX_FILES) { bad = 1; break; }
        snprintf(w->file[w->nfile], sizeof w->file[0], "mpk%d_%u.dat", scn, g);
        uint8_t *b = f->read(f->u, w->file[w->nfile], &len);
        if (!b || len > 0x7fffffff) { free(b); bad = 1; break; }
        uint32_t n = get(&c, wn);
        for (uint32_t i = 0; i < n && !bad && !c.bad; i++) {
            uint32_t id = get(&c, wid), size = get(&c, wsize);
            if (c.bad || size > len - at) { bad = 1; break; }
            if (size) bad = read_map(w, scn, w->nfile, id, b + at, size, (uint32_t)at) != 0;
            at += size;
        }
        if (at != len) bad = 1;
        free(b);
        w->nfile++;
    }
    bad |= c.bad;
    free(h);
    return bad ? -1 : 0;
}

#define FNV0 0xcbf29ce484222325ull
static uint64_t fnv(uint64_t h, const void *p, size_t n) {
    const uint8_t *b = p;
    while (n--) h = (h ^ *b++) * 0x100000001b3ull;
    return h;
}
static uint64_t fnv32(uint64_t h, uint32_t v) {  /* the same on every platform */
    uint8_t b[4] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24)};
    return fnv(h, b, 4);
}
static uint64_t world_digest(const rando_world *w) {  /* everything placement and patches use */
    uint64_t h = FNV0;
    for (int i = 0; i < w->nfile; i++) h = fnv(h, w->file[i], strlen(w->file[i]) + 1);
    for (const chest_t *c = w->chest; c < w->chest + w->nchest; c++) {
        h = fnv32(fnv32(fnv32(h, c->scn), c->file), c->map);
        h = fnv32(fnv32(fnv32(fnv32(h, c->ev), c->line), c->flag), c->monster);
        h = fnv32(fnv32(h, c->regs), c->plain);
        for (int i = 0; i < 3; i++) h = fnv32(fnv32(h, c->off[i]), c->val[i]);
    }
    for (const shop_t *s = w->shop; s < w->shop + w->nshop; s++) {
        h = fnv32(fnv32(fnv32(h, s->scn), s->file), s->map);
        h = fnv32(fnv32(fnv32(fnv32(fnv32(h, s->ev), s->line), s->type), s->off), s->n);
        for (int i = 0; i < s->n; i++) h = fnv32(h, s->id[i]);
    }
    for (const box_t *b = w->box; b < w->box + w->nbox; b++) {
        h = fnv32(fnv32(fnv32(h, b->scn), b->file), b->flag);
        for (int i = 0; i < NHELD; i++) h = fnv32(fnv32(h, b->off[i]), b->val[i]);
    }
    h = fnv(h, w->group, sizeof w->group);
    for (const writer_t *x = w->writer; x < w->writer + w->nwriter; x++) h = fnv32(h, (uint32_t)x->group << 16 | x->flag);
    for (int m = 0; m < 2; m++) {
        const rec_t *r = m ? w->magic : w->item;
        for (int i = 0, n = m ? w->nmagic : w->nitem; i < n; i++) h = fnv32(fnv32(fnv32(h, r[i].off), r[i].price), r[i].cat);
    }
    for (int i = 0; i < w->ngift; i++) h = fnv32(fnv32(h, w->gift[i].off), (uint32_t)w->gift[i].file << 8 | w->gift[i].job);
    for (int i = 0; i < NBOSS * 3; i++) { const place_t *q = &w->place[i / 3][i % 3]; h = fnv32(fnv32(fnv32(h, q->off), (uint32_t)q->x << 16 | q->y), q->id); }
    for (int i = 0; i < w->njob; i++) h = fnv(fnv32(h, w->job[i].off), w->job[i].b, JOB);
    for (int i = 0; i < w->nmon; i++) h = fnv(fnv32(fnv32(h, w->mon[i].there | w->mon[i].random << 1), w->mon[i].off), w->mon[i].b, MON);
    for (int s = 0; s < NGROUP; s++) for (int i = 0; i < MAX_FORMS; i++) h = fnv32(h, w->form[s][i].ok | w->form[s][i].used << 1 | w->form[s][i].stays << 2 | w->form[s][i].known << 3 | w->form[s][i].level << 8);
    for (int i = 0; i < w->nenc; i++) h = fnv32(fnv32(fnv32(h, w->enc[i].off), (uint32_t)w->enc[i].file << 16 | w->enc[i].form), w->enc[i].map << 8 | w->enc[i].scn);
    return h;
}

/* any files with the right shape; rando_load also wants the known data */
static rando_world *load_any(const rando_files *f) {
    rando_world *w = calloc(1, sizeof *w);
    size_t len = 0;
    if (!w || !(w->chest = malloc(MAX_CHESTS * sizeof *w->chest)) || !(w->shop = malloc(MAX_SHOPS * sizeof *w->shop))
        || !(w->enc = malloc(MAX_ENC * sizeof *w->enc))) goto fail;
    snprintf(w->file[w->nfile++], sizeof w->file[0], "boot_data.dat");
    snprintf(w->file[w->nfile++], sizeof w->file[0], "form.bin");  /* FORM_FILE */
    uint8_t *b = f->read(f->u, w->file[0], &len);
    int bad = !b || len > 0x7fffffff || read_boot(w, b, len);
    free(b);
    uint8_t *fb = bad ? NULL : f->read(f->u, "form.bin", &len);
    bad = bad || !fb || len > 0x7fffffff || read_forms(w, fb, len);
    for (int i = 0; i < NSCN && !bad; i++) bad = read_chapter(w, f, k_scn[i]) != 0;
    if (!bad) random_monsters(w, fb);
    w->bosses = !bad;
    for (int k = 0; k < NBOSS; k++) {
        if (k_boss[k].id >= w->nmon || !w->mon[k_boss[k].id].there) w->bosses = 0;
        for (int q = 0; q < 3; q++) if (k_boss[k].at[q].form && w->place[k][q].id != k_boss[k].id) w->bosses = 0;
    }
    free(fb);
    if (!bad) return w;
fail:
    rando_free(w);
    return NULL;
}
rando_world *rando_load(const rando_files *f, const char **why) {
    rando_world *w = load_any(f);
    *why = NULL;
    if (w && world_digest(w) == KNOWN) return w;
    *why = w ? "The randomizer does not know this game data." : "The game data cannot be read. Import the game again.";
    rando_free(w);
    return NULL;
}
void rando_free(rando_world *w) {
    if (!w) return;
    free(w->chest); free(w->shop); free(w->enc); free(w);
}

/* ------------------------------------------------------------------ placement: the order of every draw is the reference's */

static uint32_t below(uint64_t *x, uint32_t n) {  /* splitmix64, 0 .. n - 1 (fourjob.c) */
    uint64_t z = *x += 0x9e3779b97f4a7c15ull;
    z = (z ^ z >> 30) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ z >> 27) * 0x94d049bb133111ebull;
    z ^= z >> 31;
    return (uint32_t)((z >> 32) * n >> 32);
}
/* one stream per switch (0 chests .. 3 prices) and chapter: a switch never changes what another one does */
static uint64_t stream(uint64_t seed, int sw, int scn) { return (seed & 0xffffffffffull) | (uint64_t)(16 + sw) << 40 | (uint64_t)scn << 48; }

typedef struct { rando_list *l; const rando_world *w; int cap; } out_t;
static int put(out_t *o, int file, uint32_t off, int len, uint32_t was, uint32_t now) {
    if (o->l->n == o->cap) {
        int cap = o->cap ? o->cap * 2 : 1024;
        rando_patch *p = realloc(o->l->p, (size_t)cap * sizeof *p);
        if (!p) return -1;
        o->l->p = p; o->cap = cap;
    }
    o->l->p[o->l->n++] = (rando_patch){o->w->file[file], off, was, now, (uint8_t)len};
    return 0;
}

static int written(const rando_world *w, const chest_t *c) {  /* a script opens or closes it: the second copy of a chest from an earlier chapter */
    for (const writer_t *x = w->writer; x < w->writer + w->nwriter; x++)
        if (x->flag == c->flag && (x->group == ANY_GROUP || x->group == w->group[c->scn])) return 1;
    return 0;
}
static int two_faced(const rando_world *w, const chest_t *c) {  /* one flag, two contents: the player gets one of them, so both stay */
    for (const chest_t *d = w->chest; d < w->chest + w->nchest; d++)
        if (d->scn == c->scn && d->flag == c->flag && memcmp(d->val, c->val, sizeof c->val)) return 1;
    return 0;
}
/* fangs and Mog coins: the flags of their chests, and the maps of the places that hang together with theirs without a closed door (rando/collectibles.md 4
 * on the decomp branch): only there may they go, so none can end up behind a door that closes for good */
static const struct { uint8_t scn; uint16_t flag[5], map[30]; } k_near[] = {
    {0, {140}, {900, 901, 902}},
    {2, {55}, {300, 301, 304, 500, 501, 502, 505, 506, 901, 902, 1001, 1002, 1004, 1006, 1007, 1008, 1010, 1011, 1012, 1013, 1017, 1020, 1021, 1056, 1062, 1400, 1401, 1402, 1403}},
    {6, {311}, {400, 404, 900, 1002, 1003, 1004, 1102, 1103, 1106, 1110, 1114, 1115, 1116, 1117, 1118, 1120, 1122, 1123, 2001, 2002, 2003, 2004, 2005, 2006, 2007, 2008, 2010, 2012}},
    {11, {48, 49, 59, 57}, {1850, 2300, 2411, 2416, 2420, 2425, 2430, 2435, 2500, 2501, 2503, 2504, 2600, 2610, 2615, 2630, 2640, 2642}},
    {11, {4}, {1600, 1601}},
    {11, {55}, {805}},
    {12, {75}, {400, 810, 811, 901, 903, 1601, 1610, 1611, 1612, 1621, 1622, 1631, 1633, 1634}},
    {12, {104}, {1200, 1202, 1351}},
    {12, {112}, {1445, 1447, 1450}},
};
#define NNEAR ((int)(sizeof k_near / sizeof *k_near))
static int near_of(const chest_t *c) {  /* the row of a fang or coin that may move, -1 = none */
    if (!c->val[1] || c->val[0] < 443 || c->val[0] > 446 || c->monster) return -1;
    for (int i = 0; i < NNEAR; i++) for (int k = 0; k < 5 && k_near[i].scn == c->scn; k++) if (k_near[i].flag[k] && k_near[i].flag[k] == c->flag) return i;
    return -1;
}
static int kept(const rando_world *w, const chest_t *c) {
    if (!c->val[1] && !c->val[2]) return 1;  /* empty */
    if (RANDO_KEEP_MONSTER_BOXES && c->monster) return 1;
    if (written(w, c)) return 1;
    if (two_faced(w, c)) return 1;
    return RANDO_KEEP_COUNTED && c->val[1] && counted(c->val[0]);
}
static int weakest(const rando_world *w, int scn, uint32_t map) {  /* level of the weakest group that attacks on that map; 0 = none does */
    int low = 0;
    for (const enc_t *e = w->enc; e < w->enc + w->nenc; e++) {
        if (e->scn != scn || e->map != map || e->form >= MAX_FORMS) continue;
        const form_t *f = &w->form[scn][e->form];
        if (f->known && (!low || f->level < low)) low = f->level;
    }
    return low;
}
static int guard_level(const rando_world *w, int scn, uint32_t form) { return form < MAX_FORMS && w->form[scn][form].known ? w->form[scn][form].level : 999; }
static int guard_fits(int guard, int low) { return guard * 100 <= low * 120 + 100; }
/* any chest: a monster chest and a treasure box of a place whose monsters are as strong trade everything but flag and sound. loc, first, give, n: place_chests */
static int place_any(out_t *o, uint64_t seed, int a, int z, const int *loc, const int *first, int *give, int n, uint32_t (*held)[3]) {
    const rando_world *w = o->w;
    const int scn = w->chest[a].scn;
    int from[MAX_BOXES], place[MAX_BOXES], nb = 0;
    uint8_t used[MAX_CHESTS] = {0};
    (void)first; (void)give;
    for (int i = 0; i < w->nbox; i++) if (w->box[i].scn == scn) { place[nb] = i; from[nb++] = i; }
    uint64_t x = stream(seed, 12, scn);
    for (int i = nb - 1; i > 0; i--) { int j = (int)below(&x, (uint32_t)i + 1), t = from[i]; from[i] = from[j]; from[j] = t; }
    for (int b = 0; b < nb; b++) {
        const box_t *g = &w->box[from[b]], *at = &w->box[place[b]];
        const int level = guard_level(w, scn, g->val[0]);
        int p[MAX_CHESTS / 16], np = 0;
        for (int k = 0; k < n; k++) {
            int in = !used[k] && !(held[k][0] >= 443 && held[k][0] <= 446);
            for (int c = a; c < z && in; c++) if (loc[c] == k) in = w->chest[c].plain && guard_fits(level, weakest(w, scn, w->chest[c].map));
            if (in && np < (int)(sizeof p / sizeof *p)) p[np++] = k;
        }
        uint32_t now[NHELD];
        memcpy(now, g->val, sizeof now);
        const int j = (int)below(&x, (uint32_t)np + 1);
        if (j < np) {
            const int k = p[j];
            used[k] = 1;
            for (int c = a; c < z; c++)
                for (int i = 0; i < NMON && loc[c] == k; i++) if (put(o, w->chest[c].file, w->chest[c].regs + 6u * k_monster[i], 4, 0, g->val[i])) return -1;
            memset(now, 0, sizeof now);
            memcpy(now + NMON, held[k], 3 * sizeof *now);
            memcpy(held[k], g->val + NMON, 3 * sizeof *now);
        }
        for (int i = 0; i < NHELD; i++) if (put(o, at->file, at->off[i], 4, at->val[i], now[i])) return -1;
    }
    return 0;
}
static int place_chests(out_t *o, uint64_t seed, int collect, int any) {
    const rando_world *w = o->w;
    int *loc = malloc((size_t)(w->nchest + 1) * 3 * sizeof *loc), rc = 0;  /* per line: its place in the chapter's list; then two lists of lines */
    if (!loc) return -1;
    int *first = loc + w->nchest + 1, *give = first + w->nchest + 1;
    for (int a = 0, z; a < w->nchest && !rc; a = z) {
        int n = 0;
        for (z = a; z < w->nchest && w->chest[z].scn == w->chest[a].scn; z++) {
            const chest_t *c = &w->chest[z];
            loc[z] = -1;
            if (kept(w, c)) continue;
            int k = 0;  /* same flag and contents in one chapter = one chest, in two states of a map */
            while (k < n && (w->chest[first[k]].flag != c->flag || memcmp(w->chest[first[k]].val, c->val, sizeof c->val))) k++;
            if (k == n) { first[n] = give[n] = z; n++; }
            loc[z] = k;
        }
        uint64_t x = stream(seed, 0, w->chest[a].scn);
        for (int i = n - 1; i > 0; i--) { int j = (int)below(&x, (uint32_t)i + 1), t = give[i]; give[i] = give[j]; give[j] = t; }
        if (collect) {  /* a fang or coin and a chest of the places around it trade what they hold */
            const int moving = n;
            uint8_t used[MAX_CHESTS] = {0};
            uint64_t y = stream(seed, 11, w->chest[a].scn);
            for (int c = a; c < z; c++) {
                const chest_t *t = &w->chest[c];
                if (near_of(t) < 0 || written(w, t) || two_faced(w, t)) continue;
                int k = moving;
                while (k < n && (w->chest[first[k]].flag != t->flag || memcmp(w->chest[first[k]].val, t->val, sizeof t->val))) k++;
                if (k == n) { first[n] = give[n] = c; n++; }
                loc[c] = k;
            }
            for (int m = moving; m < n; m++) {
                const int row = near_of(&w->chest[first[m]]);
                int p[MAX_CHESTS / 16], np = 0;
                for (int k = 0; k < moving; k++) {
                    int in = !used[k];
                    for (int c = a; c < z && in; c++) {
                        if (loc[c] != k) continue;
                        in = 0;
                        for (int q = 0; q < 30 && !in; q++) in = k_near[row].map[q] && k_near[row].map[q] == w->chest[c].map;
                    }
                    if (in && np < (int)(sizeof p / sizeof *p)) p[np++] = k;
                }
                int j = (int)below(&y, (uint32_t)np + 1), t = give[m];
                if (j < np) { used[p[j]] = 1; give[m] = give[p[j]]; give[p[j]] = t; }
            }
        }
        uint32_t (*held)[3] = malloc((size_t)(n + 1) * sizeof *held);
        if (!held) { rc = -1; break; }
        for (int k = 0; k < n; k++) memcpy(held[k], w->chest[give[k]].val, sizeof held[k]);
        if (any) rc = place_any(o, seed, a, z, loc, first, give, n, held);
        for (int c = a; c < z && !rc; c++)
            for (int i = 0; i < 3 && loc[c] >= 0 && !rc; i++) rc = put(o, w->chest[c].file, w->chest[c].off[i], 4, w->chest[c].val[i], held[loc[c]][i]);
        free(held);
    }
    free(loc);
    return rc;
}

/* monster chests of a chapter: the monsters and what they guard trade places together; the flag, the sound, the background and the music stay with the place */
static int place_boxes(out_t *o, uint64_t seed) {
    const rando_world *w = o->w;
    for (int a = 0, z; a < w->nbox; a = z) {
        int from[MAX_BOXES], n = 0;
        for (z = a; z < w->nbox && w->box[z].scn == w->box[a].scn; z++) from[n++] = z;
        uint64_t x = stream(seed, 12, w->box[a].scn);
        for (int i = n - 1; i > 0; i--) { int j = (int)below(&x, (uint32_t)i + 1), t = from[i]; from[i] = from[j]; from[j] = t; }
        for (int i = 0; i < n; i++)
            for (int k = 0; k < NHELD; k += k ? 1 : NMON) if (put(o, w->box[a + i].file, w->box[a + i].off[k], 4, w->box[a + i].val[k], w->box[from[i]].val[k])) return -1;
    }
    return 0;
}

/* deals the n entries id[] (own[] = the shop of each) out again: shuffled, then a shop's repeat is swapped with the first entry after a random
 * place that makes both shops right. After 200 tries nothing changes. have = shops x MAX_RECORDS counters */
static void deal(uint64_t *x, const uint16_t *id, const uint16_t *own, int n, int shops, uint16_t *now, uint16_t *have) {
#define HAVE(s, i) have[(size_t)(s) * MAX_RECORDS + (i)]
    for (int t = 0; t < 200; t++) {
        memcpy(now, id, (size_t)n * sizeof *now);
        for (int i = n - 1; i > 0; i--) { int j = (int)below(x, (uint32_t)i + 1); uint16_t v = now[i]; now[i] = now[j]; now[j] = v; }
        memset(have, 0, (size_t)shops * MAX_RECORDS * sizeof *have);
        for (int i = 0; i < n; i++) HAVE(own[i], now[i])++;
        int ok = 1;
        for (int i = 0; i < n && ok; i++) {
            if (HAVE(own[i], now[i]) < 2) continue;
            int st = (int)below(x, (uint32_t)n);
            ok = 0;
            for (int d = 0; d < n && !ok; d++) {
                int j = (st + d) % n;
                if (own[j] == own[i] || HAVE(own[j], now[i]) || HAVE(own[i], now[j])) continue;
                HAVE(own[i], now[i])--; HAVE(own[j], now[j])--;
                uint16_t v = now[i]; now[i] = now[j]; now[j] = v;
                HAVE(own[i], now[i])++; HAVE(own[j], now[j])++;
                ok = 1;
            }
        }
        if (ok) return;
    }
    memcpy(now, id, (size_t)n * sizeof *now);
#undef HAVE
}
static int in_class(const rando_world *w, int cl, int id) {  /* 0 weapons, 1 armour, 2 spells */
    int c = cl < 2 ? w->item[id].cat : 0;
    return cl == 2 || (cl == 0 ? c >= 1 && c <= 14 : c >= 16 && c <= 23);
}
static int place_stock(out_t *o, uint64_t seed, int type) {  /* type: 0 shops, 1 spells */
    const rando_world *w = o->w;
    int rc = 0;
    int *lot = malloc((size_t)(w->nshop + 1) * 2 * sizeof *lot), *first = lot ? lot + w->nshop + 1 : NULL;  /* per shop line: its shop; per shop: a line */
    uint16_t *id = malloc(3 * MAX_DEAL * sizeof *id), *own = id ? id + MAX_DEAL : NULL, *now = id ? own + MAX_DEAL : NULL, *have = NULL;
    if (!lot || !id) rc = -1;
    for (int a = 0, z; a < w->nshop && !rc; a = z) {
        int shops = 0;
        for (z = a; z < w->nshop && w->shop[z].scn == w->shop[a].scn; z++) {
            const shop_t *s = &w->shop[z];
            lot[z] = -1;
            if (s->type != type) continue;  /* (an item shop has no weapon or armour to move) */
            int k = 0;  /* same stock in one chapter = one shop */
            while (k < shops && (w->shop[first[k]].n != s->n || memcmp(w->shop[first[k]].id, s->id, s->n * sizeof s->id[0]))) k++;
            if (k == shops) first[shops++] = z;
            lot[z] = k;
        }
        if (!shops) continue;
        free(have);
        if (!(have = malloc((size_t)shops * MAX_RECORDS * sizeof *have))) { rc = -1; break; }
        for (int cl = type ? 2 : 0; cl <= (type ? 2 : 1) && !rc; cl++) {
            int n = 0;
            for (int k = 0; k < shops; k++)
                for (int i = 0; i < w->shop[first[k]].n; i++)
                    if (in_class(w, cl, w->shop[first[k]].id[i])) {
                        if (n == MAX_DEAL) { rc = -1; goto done; }
                        id[n] = w->shop[first[k]].id[i]; own[n++] = (uint16_t)k;
                    }
            uint64_t x = stream(seed, 1 + type, w->shop[a].scn) ^ (uint64_t)(cl == 1) << 56;
            deal(&x, id, own, n, shops, now, have);
            for (int c = a; c < z && !rc; c++) {
                if (lot[c] < 0) continue;
                const shop_t *s = &w->shop[c];
                int e = 0;
                while (e < n && own[e] != lot[c]) e++;
                for (int i = 0; i < s->n && !rc; i++)
                    if (in_class(w, cl, s->id[i])) rc = put(o, s->file, s->off + 2 * (uint32_t)i, 2, s->id[i], now[e++]);
            }
        }
    }
done:
    free(lot); free(id); free(have);
    return rc;
}
/* ---- shops on Wild: goods also trade with the chapters one step before and after on the same side. The demo's chapter (1) and 14, 15 have no neighbour */
static const uint8_t k_steps[][2] = {{0, 2}, {2, 4}, {4, 6}, {6, 8}, {8, 10}, {0, 3}, {3, 5}, {5, 7}, {7, 9}, {9, 10}, {10, 11}, {11, 12}};  /* Prologue, Light, Dark, Dusk, the Finale */
enum { FINALE = 11, NKIND = 25 };
static const uint16_t k_first_spells[] = {7, 31, 32, 33};  /* Cura, Fira, Blizzara, Thundara: they stay where they are sold first (chapters 2 and 3) */
/* the kind of a thing for the shops' rules, in placing (may_sell, place_wild) and in checking (wild_wrong): spells have one, an item its category, one past the known ones counts as kind 0 */
static int kind_of(const rando_world *w, int type, int id) { return type ? 0 : w->item[id].cat < NKIND ? w->item[id].cat : 0; }
typedef struct { uint32_t cheapest[NGROUP][NKIND]; int cross; } stock_t;  /* price + 1, 0 = that kind is not sold there; cross: jobs from both sides */
/* every rule about where a thing may go is in here: may chapter `to` sell a thing that chapter `home` sells normally? */
static int may_sell(const rando_world *w, const stock_t *k, int type, int id, int home, int to) {
    int near = 0;
    if (home == to) return 1;
    for (size_t i = 0; i < sizeof k_steps / sizeof *k_steps; i++) near |= (k_steps[i][0] == home && k_steps[i][1] == to) || (k_steps[i][1] == home && k_steps[i][0] == to);
    if (!near) return 0;
    if (!type && !k->cross) {  /* only the Paladin (Light) has holy swords, only the Dark Knight dark ones; every other kind has a job on each side. By kind, also where "Equipment of the jobs" gives the kinds to other jobs */
        const int cat = w->item[id].cat, light = to == 2 || to == 4 || to == 6 || to == 8, dark = to == 3 || to == 5 || to == 7 || to == 9;
        if ((cat == 3 && dark) || (cat == 4 && light)) return 0;
    }
    if (type && (home == 2 || home == 3)) for (size_t i = 0; i < sizeof k_first_spells / sizeof *k_first_spells; i++) if (k_first_spells[i] == id) return 0;
    if (home == FINALE) {  /* it still sells the oldest things: nothing weaker (cheaper) than what the other one sells of that kind */
        const uint32_t least = k->cheapest[to][kind_of(w, type, id)];
        if (!least || (type ? w->magic : w->item)[id].price + 1 < least) return 0;
    }
    return 1;
}
typedef struct { uint16_t id, now, shop; uint8_t home, at; } good_t;  /* id: what stands there normally; now: what the run sells there, from chapter home */
static int place_wild(out_t *o, uint64_t seed, int type, int cross) {
    const rando_world *w = o->w;
    int rc = -1, shops = 0;
    int *lot = malloc((size_t)(w->nshop + 1) * 2 * sizeof *lot), *first = lot ? lot + w->nshop + 1 : NULL;
    good_t *g = malloc(MAX_DEAL * sizeof *g);
    stock_t *k = calloc(1, sizeof *k);
    uint8_t *have = NULL;
    if (!lot || !g || !k) goto done;
    k->cross = cross;
    for (int c = 0; c < w->nshop; c++) {
        const shop_t *s = &w->shop[c];
        lot[c] = -1;
        if (s->type != type) continue;
        int f = 0;  /* same stock in one chapter = one shop */
        while (f < shops && (w->shop[first[f]].scn != s->scn || w->shop[first[f]].n != s->n || memcmp(w->shop[first[f]].id, s->id, s->n * sizeof s->id[0]))) f++;
        if (f == shops) first[shops++] = c;
        lot[c] = f;
        for (int i = 0; i < s->n; i++) {
            uint32_t *least = &k->cheapest[s->scn][kind_of(w, type, s->id[i])];
            const uint32_t p = (type ? w->magic : w->item)[s->id[i]].price;
            if (!*least || p + 1 < *least) *least = p + 1;
        }
    }
    if (!(have = malloc((size_t)(shops + 1) * MAX_RECORDS))) goto done;
    for (int cl = type ? 2 : 0; cl <= (type ? 2 : 1); cl++) {
        int n = 0;
        uint16_t kinds[NGROUP][NKIND] = {{0}};  /* a chapter keeps at least one of every kind it sells */
        memset(have, 0, (size_t)(shops + 1) * MAX_RECORDS);
        for (int f = 0; f < shops; f++) {
            const shop_t *s = &w->shop[first[f]];
            for (int i = 0; i < s->n; i++) {
                if (!in_class(w, cl, s->id[i])) continue;
                if (n == MAX_DEAL) goto done;
                g[n++] = (good_t){s->id[i], s->id[i], (uint16_t)f, s->scn, s->scn};
                have[(size_t)f * MAX_RECORDS + s->id[i]] = 1;
                kinds[s->scn][kind_of(w, type, s->id[i])]++;
            }
        }
        uint64_t x = stream(seed, 1 + type, 255) ^ (uint64_t)(cl == 1) << 56;
        for (int pass = 0; pass < 8; pass++)  /* each place in turn trades with a random one, the first of 16 where every rule holds */
            for (int i = 0; i < n; i++)
                for (int t = 0; t < 16; t++) {
                    good_t *a = &g[i], *b = &g[below(&x, (uint32_t)n)];
                    const int ka = kind_of(w, type, a->now), kb = kind_of(w, type, b->now);
                    if (a->shop == b->shop || have[(size_t)a->shop * MAX_RECORDS + b->now] || have[(size_t)b->shop * MAX_RECORDS + a->now]) continue;
                    if (!may_sell(w, k, type, a->now, a->home, b->at) || !may_sell(w, k, type, b->now, b->home, a->at)) continue;
                    if (a->at != b->at && ka != kb && (kinds[a->at][ka] < 2 || kinds[b->at][kb] < 2)) continue;
                    have[(size_t)a->shop * MAX_RECORDS + a->now] = have[(size_t)b->shop * MAX_RECORDS + b->now] = 0;
                    have[(size_t)a->shop * MAX_RECORDS + b->now] = have[(size_t)b->shop * MAX_RECORDS + a->now] = 1;
                    kinds[a->at][ka]--; kinds[b->at][kb]--; kinds[a->at][kb]++; kinds[b->at][ka]++;
                    const uint16_t v = a->now;
                    const uint8_t h = a->home;
                    a->now = b->now; a->home = b->home; b->now = v; b->home = h;
                    break;
                }
        for (int c = 0; c < w->nshop; c++) {
            if (lot[c] < 0) continue;
            const shop_t *s = &w->shop[c];
            int e = 0;
            while (e < n && g[e].shop != lot[c]) e++;
            for (int i = 0; i < s->n; i++) if (in_class(w, cl, s->id[i]) && put(o, s->file, s->off + 2 * (uint32_t)i, 2, s->id[i], g[e++].now)) goto done;
        }
    }
    rc = 0;
done:
    free(lot); free(g); free(k); free(have);
    return rc;
}
static int place_prices(out_t *o, uint64_t seed, int wild) {
    uint64_t x = stream(seed, 3, 0);
    for (int m = 0; m < 2; m++) {
        const rec_t *r = m ? o->w->magic : o->w->item;
        for (int i = 0, n = m ? o->w->nmagic : o->w->nitem; i < n; i++) {
            uint32_t f = wild ? 20 + below(&x, 381) : 50 + below(&x, 101), p = r[i].price;  /* drawn for every record, so one left out moves nothing */
            if (!p || p >= 1000000) continue;
            uint32_t q = p * f / 100;
            if (q >= 100) q -= q % 10;
            if (put(o, 0, r[i].off, 4, p, q ? q : 1)) return -1;
        }
    }
    return 0;
}

/* ---- the jobs: 1 Jobless and 13 Memorist never change; the seven jobs of the Prologue only trade among themselves when it goes wild */
static const uint8_t k_prologue[] = {2, 3, 4, 5, 6, 7, 8, 0}, k_later[] = {9, 10, 11, 12, 14, 15, 16, 17, 18, 0}, k_jobs[] = {2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 14, 15, 16, 17, 18, 0};
static const uint8_t k_alike[5][6] = {{2, 3, 9, 12, 15}, {4, 10, 16}, {8, 11, 14}, {5, 17}, {6, 18}};   /* stats, light */
static const uint8_t k_armor[4][6] = {{2, 9, 12, 15}, {3, 4, 10, 16}, {5, 6, 7, 17, 18}, {8, 11, 14}};  /* weapons, light: jobs with the same armor */
#define LEVELS 20
#define WEAPON_BITS 0x3fffu    /* dagger .. boomerang */
#define ARMOR_BITS 0x3f8000u   /* shield, head, body; accessories and the rest stay */
typedef struct { uint8_t type; uint16_t id; } row_t;  /* what a job level teaches: 1 ability, 2 skill, 3 one more slot, 0 nothing */

static void shuffle8(uint64_t *x, uint8_t *a, int n) { for (int i = n - 1; i > 0; i--) { int j = (int)below(x, (uint32_t)i + 1); uint8_t t = a[i]; a[i] = a[j]; a[j] = t; } }
static void shuffle_rows(uint64_t *x, row_t *a, int n) { for (int i = n - 1; i > 0; i--) { int j = (int)below(x, (uint32_t)i + 1); row_t t = a[i]; a[i] = a[j]; a[j] = t; } }
static int family(row_t r) {  /* White, Black, Summon, Red Magic Lv. 1 .. 8: ids in the order of their rank */
    return r.type != 1 ? 0 : r.id >= 19 && r.id <= 26 ? 1 : r.id >= 29 && r.id <= 36 ? 2 : r.id >= 39 && r.id <= 46 ? 3 : r.id >= 49 && r.id <= 56 ? 4 : 0;
}
static int needs(int job) { return job == 17 ? 71 : job == 18 ? 85 : 0; }  /* Seer, Magus: the ability that shows the job's own skills */
static void in_order(int job, row_t *r) {
    for (int i = 0; i < LEVELS; i++)  /* the ranks of a family rise */
        for (int j = i + 1; j < LEVELS; j++)
            if (family(r[i]) && family(r[i]) == family(r[j]) && r[j].id < r[i].id) { row_t t = r[i]; r[i] = r[j]; r[j] = t; }
    if (!needs(job)) return;
    int at = 0, first = 0;
    const int lo = job == 17 ? 234 : 243;
    while (at < LEVELS - 1 && !(r[at].type == 1 && r[at].id == needs(job))) at++;
    while (first < LEVELS - 1 && !(r[first].type == 2 && r[first].id >= lo && r[first].id < (job == 17 ? 243 : 251))) first++;
    if (at > first) { row_t t = r[at]; r[at] = r[first]; r[first] = t; }
}
static int place_abilities(out_t *o, uint64_t seed, int wild) {
    const rando_world *w = o->w;
    row_t row[19][LEVELS], pool[17 * LEVELS];
    uint64_t x = stream(seed, 4, 0);
    int n = 0, rc = 0;
    for (const uint8_t *j = k_jobs; *j; j++)
        for (int i = 0; i < LEVELS; i++) {
            const uint8_t *b = w->job[*j].b + 24 + 5 * i;
            row[*j][i] = (row_t){b[2], (uint16_t)be16(b + 3)};
        }
#define ROAMS(j, r) ((r).type == 1 && (r).id != needs(j))  /* abilities trade places between the jobs, skills stay with the job whose command shows them */
    if (wild) {
        for (const uint8_t *j = k_jobs; *j; j++) for (int i = 0; i < LEVELS; i++) if (ROAMS(*j, row[*j][i])) pool[n++] = row[*j][i];
        shuffle_rows(&x, pool, n);
        n = 0;
        for (const uint8_t *j = k_jobs; *j; j++) for (int i = 0; i < LEVELS; i++) if (ROAMS(*j, row[*j][i])) row[*j][i] = pool[n++];
    }
#undef ROAMS
#define TAUGHT(r) ((r).type == 1 || (r).type == 2)
    for (const uint8_t *j = k_jobs; *j && !rc; j++) {
        row_t *r = row[*j];
        n = 0;
        for (int i = 0; i < LEVELS; i++) if (TAUGHT(r[i])) pool[n++] = r[i];
        shuffle_rows(&x, pool, n);
        n = 0;
        for (int i = 0; i < LEVELS; i++) if (TAUGHT(r[i])) r[i] = pool[n++];
        in_order(*j, r);
        for (int i = 0; i < LEVELS && !rc; i++) {
            const uint8_t *b = w->job[*j].b + 24 + 5 * i;
            const uint32_t off = w->job[*j].off + 24 + 5 * (uint32_t)i;
            if (TAUGHT(r[i])) rc = put(o, 0, off + 2, 1, b[2], r[i].type) || put(o, 0, off + 3, 2, be16(b + 3), r[i].id);
        }
    }
#undef TAUGHT
    return rc ? -1 : 0;
}
/* the bosses at the end of the Prologue: with stats or abilities on Wild a job can end up with a mage's body and no magic. So no job of the Prologue has a weaker
 * body than the original Red Mage; it only raises values */
static uint8_t least(int job, int at) {  /* at: byte of the job, in percent */
    static const uint8_t body[16] = {[9] = 87 /* HP */, [11] = 42 /* strength */, [12] = 44 /* speed */, [13] = 42 /* vitality */};
    return job < 2 || job > 8 ? 0 : body[at];
}
static int place_growth(out_t *o, uint64_t seed, int level, int wild) {  /* wild: the stats or the abilities are */
    uint64_t x = stream(seed, 5, 0);
    uint8_t whose[19] = {0};
    for (int g = 0; level && g < (level == 2 ? 2 : 5); g++) {
        const uint8_t *j = level == 1 ? k_alike[g] : g ? k_later : k_prologue;
        const int n = (int)strlen((const char *)j);
        uint8_t from[16];
        memcpy(from, j, (size_t)n);
        shuffle8(&x, from, n);
        for (int i = 0; i < n; i++) whose[j[i]] = from[i];
    }
    for (const uint8_t *j = k_jobs; *j; j++)
        for (int k = 9; k < 16; k++) {  /* HP, MP, strength, speed, vitality, intellect, mind in percent */
            const uint8_t was = o->w->job[*j].b[k], got = whose[*j] ? o->w->job[whose[*j]].b[k] : was, min = wild ? least(*j, k) : 0, now = got < min ? min : got;
            if ((whose[*j] || now != was) && put(o, 0, o->w->job[*j].off + (uint32_t)k, 1, was, now)) return -1;
        }
    return 0;
}
static int place_gear(out_t *o, uint64_t seed, int wild) {
    const rando_world *w = o->w;
    uint64_t x = stream(seed, 6, 0);
    uint32_t mask[19];
    for (const uint8_t *j = k_jobs; *j; j++) mask[*j] = be32(w->job[*j].b + 5);
    for (int g = 0; g < (wild ? 2 : 4); g++) {
        const uint8_t *j = !wild ? k_armor[g] : g ? k_later : k_prologue;
        const int n = (int)strlen((const char *)j);
        for (int m = 0; m < (wild ? 2 : 1); m++) {
            const uint32_t bits = m ? ARMOR_BITS : WEAPON_BITS;
            uint8_t from[16];
            memcpy(from, j, (size_t)n);
            shuffle8(&x, from, n);
            for (int i = 0; i < n; i++) mask[j[i]] = (mask[j[i]] & ~bits) | (be32(w->job[from[i]].b + 5) & bits);
        }
    }
    for (const uint8_t *j = k_jobs; *j; j++) if (put(o, 0, w->job[*j].off + 5, 4, be32(w->job[*j].b + 5), mask[*j])) return -1;
    return 0;
}

/* ---- the order of the jobs: Light's five own jobs (odd ids) trade their chapters, Dark's five too; the seven of both sides stay */
void rando_order(uint64_t seed, uint8_t now[19]) {
    uint64_t x = stream(seed, 7, 0);
    for (int i = 0; i < 19; i++) now[i] = (uint8_t)i;
    for (int side = 0; side < 2; side++)
        for (int i = 4; i > 0; i--) {
            const int j = (int)below(&x, (uint32_t)i + 1), a = 9 + side + 2 * i, b = 9 + side + 2 * j;
            const uint8_t v = now[a]; now[a] = now[b]; now[b] = v;
        }
}
static int place_order(out_t *o, uint64_t seed) {
    uint8_t now[19];
    rando_order(seed, now);
    for (const gift_t *g = o->w->gift; g < o->w->gift + o->w->ngift; g++) if (put(o, g->file, g->off, 1, g->job, now[g->job])) return -1;
    return 0;
}

/* ---- the monsters */
enum { NEAR_LEVEL, WILD, WILD_EARLY };  /* early: before the first jobs the party is Jobless, so nothing much stronger */
static int fits(int old, int now, int wild) {  /* a place whose monsters had level `old` takes level `now` */
    if (wild == WILD_EARLY && now * 100 > old * 130 + 100) return 0;
    return wild ? now * 100 >= old * 50 - 200 && now * 100 <= old * 150 + 200 : now * 100 >= old * 80 - 100 && now * 100 <= old * 120 + 100;
}
static void trade(uint64_t *x, const uint8_t *level, const uint8_t *wild, int n, uint16_t *who) {  /* place i gets thing who[i]; everything stays in play */
    for (int i = 0; i < n; i++) who[i] = (uint16_t)i;
    for (int t = 0; t < 8; t++)
        for (int i = 0; i < n; i++) {
            int j = (int)below(x, (uint32_t)n);
            if (fits(level[i], level[who[j]], wild[i]) && fits(level[j], level[who[i]], wild[j])) { uint16_t v = who[i]; who[i] = who[j]; who[j] = v; }
        }
}
static int place_foes(out_t *o, uint64_t seed, int wild, int hard) {  /* hard: "Easier start" is off */
    const rando_world *w = o->w;
    for (int s = 0; s < NGROUP; s++) {
        uint16_t id[MAX_FORMS], who[MAX_FORMS], now[MAX_FORMS];
        uint8_t level[MAX_FORMS], how[MAX_FORMS];
        int n = 0;
        for (int i = 0; i < MAX_FORMS; i++)
            if (w->form[s][i].ok && w->form[s][i].used && !w->form[s][i].stays) { id[n] = (uint16_t)i; how[n] = !wild ? NEAR_LEVEL : w->form[s][i].early && !hard ? WILD_EARLY : WILD; level[n++] = w->form[s][i].level; }
        if (!n) continue;
        uint64_t x = stream(seed, 8, s);
        trade(&x, level, how, n, who);
        for (int i = 0; i < n; i++) now[id[i]] = id[who[i]];
        for (const enc_t *e = w->enc; e < w->enc + w->nenc; e++)
            if (e->scn == s && e->form < MAX_FORMS && w->form[s][e->form].ok && !w->form[s][e->form].stays && put(o, e->file, e->off, 2, e->form, now[e->form])) return -1;
    }
    return 0;
}
static int place_loot(out_t *o, uint64_t seed, int steal) {
    const rando_world *w = o->w;
    static const uint8_t part[2][6] = {{46, 47, 48, 50, 51, 0}, {53, 54, 0}}, size[2][6] = {{1, 1, 2, 1, 2}, {1, 2}};
    uint16_t id[MAX_RECORDS], who[MAX_RECORDS];
    uint8_t level[MAX_RECORDS], how[MAX_RECORDS] = {0};  /* NEAR_LEVEL */
    int n = 0;
    for (int i = 0; i < w->nmon; i++) {
        const uint8_t *b = w->mon[i].b;
        if (!w->mon[i].there || !w->mon[i].random) continue;
        if (steal ? !b[53] || !be16(b + 54) || !may_trade(w, be16(b + 54)) : !b[46] || !may_trade(w, be16(b + 48)) || !may_trade(w, be16(b + 51))) continue;
        id[n] = (uint16_t)i; level[n++] = b[0];
    }
    if (!n) return 0;
    uint64_t x = stream(seed, 9 + steal, 0);
    trade(&x, level, how, n, who);
    for (int i = 0; i < n; i++)
        for (int k = 0; part[steal][k]; k++) {
            const int at = part[steal][k], l = size[steal][k];
            const uint8_t *a = w->mon[id[i]].b + at, *b = w->mon[id[who[i]]].b + at;
            if (put(o, 0, w->mon[id[i]].off + (uint32_t)at, l, l == 1 ? a[0] : be16(a), l == 1 ? b[0] : be16(b))) return -1;
        }
    return 0;
}

/* ---- the bosses */
enum { FORM_FILE = 1 };  /* in rando_world.file */
static const uint8_t k_place_part[12][2] = {{0, 1}, {2, 4}, {6, 4}, {10, 4}, {14, 1}, {46, 1}, {47, 1}, {48, 2}, {50, 1}, {51, 2}, {53, 1}, {54, 2}};  /* stays with the place: level, HP, EXP, gil, AP, loot */
static const uint8_t k_own_part[4] = {15, 18, 20, 26};  /* set to the place's level: attack, defence, magic defence, spell strength */
static uint32_t level_part(int l, int i) {  /* medians of the monsters of random groups at level 5, 15 .. 75, times 10, and a straight line between: attack, hits, the other three; times 100 */
    static const uint16_t v[8][5] = {{200, 10, 10, 10, 10}, {400, 20, 50, 10, 10}, {680, 30, 80, 10, 50}, {730, 50, 70, 10, 150}, {950, 70, 90, 10, 400}, {1200, 100, 100, 70, 500}, {1530, 120, 110, 80, 670}, {1820, 160, 380, 240, 780}};
    l = l < 5 ? 5 : l > 75 ? 75 : l;
    const int k = (l - 5) / 10 > 6 ? 6 : (l - 5) / 10;
    return (uint32_t)(v[k][i] * 10 + (v[k + 1][i] - v[k][i]) * (l - 5 - 10 * k));
}
static uint32_t of(const uint8_t *b, int len) { return len == 1 ? b[0] : len == 2 ? be16(b) : be32(b); }
/* boss n at the place of boss o: attack, defences and spell strength go with the levels, attack and spells never above the stronger of the two; then attack and spells
 * by how hard the two hit, so that the fight costs the party about what the place's own costs */
static uint32_t own_part(const rando_world *w, int io, int in, int part) {
    const uint8_t *o = w->mon[k_boss[io].id].b, *n = w->mon[k_boss[in].id].b;
    const int at = k_own_part[part];
    uint64_t num = level_part(o[0], part ? part + 1 : 0), den = level_part(n[0], part ? part + 1 : 0), f;
    uint32_t own = 0, there = 0;
    if (!part) { num *= level_part(o[0], 1); den *= level_part(n[0], 1); own = (uint32_t)n[15] * n[16]; there = (uint32_t)o[15] * o[16]; }
    if (part == 3) { own = n[26]; there = o[26]; }
    f = 1000 * num / den;
    f = f < 750 ? 750 : f > 1333 ? 1333 : f;
    if (own && f > 1000) { uint64_t top = 1000ull * there / own; if (top < 1000) top = 1000; if (f > top) f = top; }
    if (!n[at]) return 0;
    uint32_t v = (uint32_t)((n[at] * f + 500) / 1000);
    if (!part || part == 3) {
        const uint32_t arm = part ? 0 : o[0] * 3u / 4;  /* what the party's armor takes off a hit at this level: only the rest does damage */
        if (v > arm) v = arm + ((v - arm) * 2u * k_boss_hit[io] + k_boss_hit[in]) / (2u * k_boss_hit[in]);
    }
    return v < 1 ? 1 : v > 255 ? 255 : v;
}
static int boss_fits(const rando_world *w, int mode, int o, int n) {  /* may boss n stand at boss o's place: 1 Shuffled, 2 Wide, 3 Wild */
    const int a = k_boss[o].kind & B_KIND, b = k_boss[n].kind & B_KIND, x = w->mon[k_boss[o].id].b[0], y = w->mon[k_boss[n].id].b[0];
    if (o == n) return 1;
    for (size_t i = 0; i < sizeof k_boss_never / sizeof k_boss_never[0]; i++) if (k_boss_never[i][0] == k_boss[o].id && k_boss_never[i][1] == k_boss[n].id) return 0;
    if ((mode < 3 && (a == B_SUMMON || b == B_SUMMON)) || (mode < 2 && a != b)) return 0;
    return y * 100 >= x * 80 - 100 && y * 100 <= x * 120 + 100 && !(k_boss[n].kind & B_FIXED && x < y) &&
           k_boss_hit[o] * 100 >= k_boss_hit[n] * 55 && k_boss_hit[o] * 100 <= k_boss_hit[n] * 180;  /* more than that would not be the same boss any more */
}
static void boss_at(const place_t *p, int o, int n, uint16_t xy[2]) {  /* the middle and the feet where the old boss had them, inside the field */
    int x = (int16_t)p->x + (k_boss[o].w - k_boss[n].w + 1024) / 2 - 512, y = (int16_t)p->y + k_boss[o].h - k_boss[n].h;
    if (x > 320 - k_boss[n].w) x = 320 - k_boss[n].w;
    xy[0] = (uint16_t)(x < 60 ? 60 : x); xy[1] = (uint16_t)(y < 19 ? 19 : y);
}
static int place_bosses(out_t *o, uint64_t seed, int mode) {
    const rando_world *w = o->w;
    int who[NBOSS];
    if (!w->bosses) return 0;
    uint64_t x = stream(seed, 13, 0);
    for (int i = 0; i < NBOSS; i++) who[i] = i;
    for (int t = 0; t < 8; t++)
        for (int i = 0; i < NBOSS; i++) {
            const int j = (int)below(&x, NBOSS);
            if (boss_fits(w, mode, i, who[j]) && boss_fits(w, mode, j, who[i])) { const int v = who[i]; who[i] = who[j]; who[j] = v; }
        }
    for (int i = 0; i < NBOSS; i++) {
        const int n = who[i];
        const mon_t *a = &w->mon[k_boss[i].id], *b = &w->mon[k_boss[n].id];
        if (n == i) continue;
        for (int q = 0; q < 3 && k_boss[i].at[q].form; q++) {
            const place_t *p = &w->place[i][q];
            uint16_t xy[2];
            boss_at(p, i, n, xy);
            if (put(o, FORM_FILE, p->off, 2, p->id, k_boss[n].id) || put(o, FORM_FILE, p->off + 2, 2, p->x, xy[0]) || put(o, FORM_FILE, p->off + 4, 2, p->y, xy[1])) return -1;
        }
        for (int k = 0; k < 12; k++) { const int at = k_place_part[k][0], l = k_place_part[k][1]; if (put(o, 0, b->off + (uint32_t)at, l, of(b->b + at, l), of(a->b + at, l))) return -1; }
        for (int k = 0; k < 4; k++) if (put(o, 0, b->off + k_own_part[k], 1, b->b[k_own_part[k]], own_part(w, i, n, k))) return -1;
    }
    return 0;
}

static int cmp_patch(const void *a, const void *b) {
    const rando_patch *p = a, *q = b;
    int c = strcmp(p->file, q->file);
    return c ? c : p->off < q->off ? -1 : p->off > q->off;
}
int rando_build(const rando_world *w, const fj_settings_t *s, rando_list *l) {
    const uint64_t seed = s->seed;
    *l = (rando_list){0};
    out_t o = {l, w, 0};
    if ((s->chests && place_chests(&o, seed, s->collect != 0, s->boxes == 2)) || (s->boxes == 1 && place_boxes(&o, seed)) || (s->shops && (s->shops == 2 ? place_wild(&o, seed, 0, s->cross != 0) : place_stock(&o, seed, 0))) || (s->spells && (s->spells == 2 ? place_wild(&o, seed, 1, 0) : place_stock(&o, seed, 1)))
        || (s->prices && place_prices(&o, seed, s->prices == 2)) || (s->order && place_order(&o, seed)) || (s->abils && place_abilities(&o, seed, s->abils == 2)) || ((s->growth || s->abils == 2) && place_growth(&o, seed, (int)s->growth, s->growth == 2 || s->abils == 2))
        || (s->gear && place_gear(&o, seed, s->gear == 2)) || (s->foes && place_foes(&o, seed, s->foes == 2, (int)s->hardstart)) || (s->drops && place_loot(&o, seed, 0)) || (s->steals && place_loot(&o, seed, 1)) || (s->bosses && place_bosses(&o, seed, (int)s->bosses))) { rando_list_free(l); return -1; }
    if (l->n) qsort(l->p, (size_t)l->n, sizeof *l->p, cmp_patch);
    return 0;
}
/* ---- the finished list against the rules (rando.h) */
typedef struct { const rando_world *w; const rando_list *l; int seen; } look_t;
static uint32_t after(look_t *k, int file, uint32_t off, int len, uint32_t was) {  /* the value the run has there; counts the change, so in the end all are accounted for */
    int lo = 0, hi = k->l->n;
    while (lo < hi) {
        const int m = (lo + hi) / 2, c = strcmp(k->l->p[m].file, k->w->file[file]);
        if (c < 0 || (!c && k->l->p[m].off < off)) lo = m + 1; else hi = m;
    }
    const rando_patch *p = lo < k->l->n ? &k->l->p[lo] : NULL;
    if (!p || p->off != off || strcmp(p->file, k->w->file[file])) return was;
    if (p->len != len || p->was != was) { k->seen = -1000000; return was; }
    k->seen++;
    return p->now;
}
static uint64_t mix(uint64_t v) { v = (v ^ v >> 31) * 0x7fb5d329728ea185ull; v = (v ^ v >> 27) * 0x81dadef4bc2dd44dull; return v ^ v >> 33; }  /* sums of these compare two heaps */
static uint64_t heap3(const uint32_t *v) { return mix(mix(mix((uint64_t)v[0] + 1) + v[1]) + v[2]); }
static const uint8_t k_loot[7] = {46, 47, 48, 50, 51, 53, 54}, k_loot_len[7] = {1, 1, 2, 1, 2, 1, 2};  /* drops (chance, two items with their weight), steal */
static int near_home(const rando_world *w, const chest_t *c, uint32_t item) {  /* a fang or coin lies there, or could have come from its own chest */
    for (const chest_t *d = w->chest; d < w->chest + w->nchest; d++) {
        const int row = d->scn == c->scn && d->val[0] == item ? near_of(d) : -1;
        for (int q = 0; row >= 0 && q < 30; q++) if (k_near[row].map[q] && k_near[row].map[q] == c->map) return 1;
    }
    return 0;
}
static int same_loot(const mon_t *m, const uint32_t *v, int from, int to) {  /* v: the parts at[from] .. at[to - 1] of k_loot */
    for (int q = from; q < to; q++) if ((k_loot_len[q] == 1 ? m->b[k_loot[q]] : be16(m->b + k_loot[q])) != v[q]) return 0;
    return 1;
}
/* shops on Wild, checked on their own: for every thing, can what each chapter sells now have come from places at most one step away? (a small flow) */
static int feed(int to, uint16_t *left, uint16_t flow[NGROUP][NGROUP], const uint32_t *way, uint32_t *seen) {
    for (int from = 0; from < NGROUP; from++) {
        if (!(way[from] >> to & 1) || *seen >> from & 1) continue;
        *seen |= 1u << from;
        if (left[from]) { left[from]--; flow[from][to]++; return 1; }
        for (int other = 0; other < NGROUP; other++) if (other != to && flow[from][other] && feed(other, left, flow, way, seen)) { flow[from][other]--; flow[from][to]++; return 1; }
    }
    return 0;
}
static const char *wild_wrong(look_t *k, int type, int cross) {
    static const uint32_t near[NGROUP] = {1 << 2 | 1 << 3, 0, 1 << 0 | 1 << 4, 1 << 0 | 1 << 5, 1 << 2 | 1 << 6, 1 << 3 | 1 << 7, 1 << 4 | 1 << 8, 1 << 5 | 1 << 9, 1 << 6 | 1 << 10, 1 << 7 | 1 << 10,
                                         1 << 8 | 1 << 9 | 1 << 11, 1 << 10 | 1 << 12, 1 << 11};
    const rando_world *w = k->w;
    const int before = k->seen, top = type ? w->nmagic : w->nitem;
    const rec_t *r = type ? w->magic : w->item;
    uint16_t (*n)[2][MAX_RECORDS] = calloc(NGROUP, sizeof *n);  /* per chapter: how many shops sell it normally, and in the run */
    uint32_t least[NGROUP][32] = {{0}}, kinds[NGROUP][2] = {{0}};
    const char *why = NULL;
    if (!n) return "there is not enough memory";
    for (int c = 0; c < w->nshop; c++) {
        const shop_t *s = &w->shop[c];
        int twin = s->type != type;
        for (int d = 0; d < c && !twin; d++) twin = w->shop[d].scn == s->scn && w->shop[d].type == type && w->shop[d].n == s->n && !memcmp(w->shop[d].id, s->id, s->n * sizeof s->id[0]);
        for (int i = 0; i < s->n && !twin; i++) {
            const uint32_t v = after(k, s->file, s->off + 2 * (uint32_t)i, 2, s->id[i]);
            const int c0 = kind_of(w, type, s->id[i]), c1 = v >= (uint32_t)top ? 0 : kind_of(w, type, (int)v);  /* (the same kinds as may_sell's: one helper) */
            if (v >= (uint32_t)top) { why = "a shop sells something of another kind"; goto done; }
            n[s->scn][0][s->id[i]]++; n[s->scn][1][v]++;
            kinds[s->scn][0] |= 1u << c0; kinds[s->scn][1] |= 1u << c1;
            if (!least[s->scn][c0] || r[s->id[i]].price + 1 < least[s->scn][c0]) least[s->scn][c0] = r[s->id[i]].price + 1;
        }
    }
    for (int c = 0; c < NGROUP; c++) if (kinds[c][0] != kinds[c][1]) { if (kinds[c][0] & ~kinds[c][1]) { why = "a chapter no longer sells a kind of weapon or armor"; goto done; } }
    for (int id = 0; id < top; id++) {
        uint16_t left[NGROUP], flow[NGROUP][NGROUP] = {{0}};
        uint32_t way[NGROUP];
        int moved = 0;
        for (int c = 0; c < NGROUP; c++) {
            left[c] = n[c][0][id]; way[c] = 1u << c | near[c]; moved |= n[c][0][id] != n[c][1][id];
            if (c == 11) for (int to = 0; to < NGROUP; to++) { const uint32_t p = least[to][kind_of(w, type, id)]; if (to != c && (!p || r[id].price + 1 < p)) way[c] &= ~(1u << to); }
            if (!type && !cross && r[id].cat == 3) way[c] &= ~(0x2a8u & ~(1u << c));  /* no holy sword to 3, 5, 7, 9; no dark one to 2, 4, 6, 8 */
            if (!type && !cross && r[id].cat == 4) way[c] &= ~(0x154u & ~(1u << c));
            if (type && (c == 2 || c == 3) && (id == 7 || (id >= 31 && id <= 33))) way[c] = 1u << c;
        }
        if (!moved) continue;
        for (int to = 0; to < NGROUP; to++) for (int q = 0; q < n[to][1][id]; q++) { uint32_t seen = 0; if (!feed(to, left, flow, way, &seen)) { why = "a shop sells something from too far away"; goto done; } }
        for (int c = 0; c < NGROUP; c++) if (left[c]) { why = "the shops have lost goods"; goto done; }
    }
done:
    free(n);
    k->seen = before;
    return why;
}
static uint64_t guard(const uint32_t *v) { return mix(mix((uint64_t)v[0] + 1) + v[6]); }  /* (background and music may stay with the place) */
const char *rando_wrong(const rando_world *w, const fj_settings_t *s, const rando_list *l) {
    const int hard = (int)s->hardstart;
    look_t k = {w, l, 0};
    /* chests and monster chests: per chapter the same prizes and the same guards (one per flag and contents) */
    for (int a = 0, z; a < w->nchest; a = z) {
        const int scn = w->chest[a].scn;
        uint64_t old = 0, now = 0, guards = 0, guards2 = 0;
        for (z = a; z < w->nchest && w->chest[z].scn == scn; z++) {
            const chest_t *c = &w->chest[z];
            uint32_t v[3], g[NMON] = {0}, any = 0;
            if (c->monster) continue;  /* (in the boxes below) */
            for (int i = 0; i < 3; i++) v[i] = after(&k, c->file, c->off[i], 4, c->val[i]);
            for (int i = 0; i < NMON && c->plain; i++) any |= g[i] = after(&k, c->file, c->regs + 6u * k_monster[i], 4, 0);
            const int moved = any || memcmp(v, c->val, sizeof v);
            if (moved && (written(w, c) || two_faced(w, c))) return "a chest that a script opens has changed";
            if (moved && ((c->val[1] && c->val[0] >= 437 && c->val[0] <= 439) || (v[1] && v[0] >= 437 && v[0] <= 439))) return "a memory has moved";
            if (v[1] ? v[0] >= (uint32_t)w->nitem || v[2] || v[1] > 99 : !v[2] && moved) return "a chest holds nothing real";
            if (moved && v[1] && v[0] >= 443 && v[0] <= 446 && !near_home(w, c, v[0])) return "a fang or Mog coin is too far away";
            if (any && (g[6] != 1 || !v[1] || !guard_fits(guard_level(w, scn, g[0]), weakest(w, scn, c->map)))) return "a monster chest is too strong for its place";
            int twin = 0;
            for (int d = a; d < z && !twin; d++) twin = w->chest[d].flag == c->flag && !w->chest[d].monster && !memcmp(w->chest[d].val, c->val, sizeof c->val);
            if (!twin) { old += heap3(c->val); now += heap3(v); if (any) guards2 += guard(g); continue; }
            for (int d = a; d < z; d++) {
                const chest_t *t = &w->chest[d];
                if (t->monster || t->flag != c->flag || memcmp(t->val, c->val, sizeof c->val)) continue;
                const int before = k.seen;
                for (int i = 0; i < 3; i++) if (after(&k, t->file, t->off[i], 4, t->val[i]) != v[i]) return "two states of one chest differ";
                for (int i = 0; i < NMON; i++) if ((t->plain ? after(&k, t->file, t->regs + 6u * k_monster[i], 4, 0) : 0) != g[i]) return "two states of one chest differ";
                k.seen = before;
            }
        }
        for (const box_t *b = w->box; b < w->box + w->nbox; b++) {
            uint32_t v[NHELD], any = 0;
            if (b->scn != scn) continue;
            for (int i = 0; i < NHELD; i++) v[i] = after(&k, b->file, b->off[i], 4, b->val[i]);
            for (int i = 0; i < NMON; i++) any |= v[i];
            int open = v[NMON + 1] && v[NMON] >= 437 && v[NMON] <= 446;  /* memories, fangs, coins: only where a monster guarded one before */
            for (const box_t *d = w->box; d < w->box + w->nbox && open; d++) open = d->scn != scn || !d->val[NMON + 1] || d->val[NMON] != v[NMON];
            if (open) return "a monster guards what must lie open";
            guards += guard(b->val);
            if (any) guards2 += guard(v);
            old += heap3(b->val + NMON); now += heap3(v + NMON);
        }
        if (old != now) return "a chapter has lost what its chests held";
        if (guards != guards2) return "a chapter has lost a monster chest";
    }
    /* shops: only weapons, armor and spells change, into the same kind; nothing twice; the chapter's goods stay the same (on Wild: wild_wrong) */
    const int shops = s->shops == 2, spells = s->spells == 2;
    for (int t = 0; t < 2; t++) if (t ? spells : shops) { const char *why = wild_wrong(&k, t, s->cross != 0); if (why) return why; }
    for (int a = 0, z; a < w->nshop; a = z) {
        uint64_t old = 0, now = 0;
        for (z = a; z < w->nshop && w->shop[z].scn == w->shop[a].scn; z++) {
            const shop_t *s = &w->shop[z];
            uint16_t v[MAX_STOCK];
            int twin = 0;
            for (int i = 0; i < s->n; i++) {
                v[i] = (uint16_t)after(&k, s->file, s->off + 2 * (uint32_t)i, 2, s->id[i]);
                if (v[i] == s->id[i]) continue;
                if (s->type ? v[i] >= w->nmagic : v[i] >= w->nitem || !((in_class(w, 0, s->id[i]) && in_class(w, 0, v[i])) || (in_class(w, 1, s->id[i]) && in_class(w, 1, v[i]))))
                    return "a shop sells something of another kind";
                for (int j = 0; j < i; j++) if (v[j] == v[i]) return "a shop sells something twice";
            }
            for (int d = a; d < z && !twin; d++) {
                if (w->shop[d].type != s->type || w->shop[d].n != s->n || memcmp(w->shop[d].id, s->id, s->n * sizeof s->id[0])) continue;
                const int before = k.seen;
                twin = 1;
                for (int i = 0; i < s->n; i++) if (after(&k, w->shop[d].file, w->shop[d].off + 2 * (uint32_t)i, 2, s->id[i]) != v[i]) return "two states of one shop differ";
                k.seen = before;
            }
            for (int i = 0; i < s->n && !twin && !(s->type ? spells : shops); i++) { old += mix((uint64_t)s->type << 32 | s->id[i]); now += mix((uint64_t)s->type << 32 | v[i]); }
        }
        if (old != now) return "a chapter's shops have lost goods";
    }
    for (int m = 0; m < 2; m++)
        for (int i = 0; i < (m ? w->nmagic : w->nitem); i++) {
            const rec_t *r = m ? &w->magic[i] : &w->item[i];
            const uint32_t p = after(&k, 0, r->off, 4, r->price);
            if (p != r->price && (!r->price || r->price >= 1000000 || !p || p > (uint64_t)r->price * 4)) return "a price is out of bounds";
        }
    {   /* the story's jobs: each of a side's five once, whichever copy of the gift is met */
        uint8_t now[19] = {0};
        uint32_t given = 0, all = 0;
        for (const gift_t *g = w->gift; g < w->gift + w->ngift; g++) {
            const uint32_t v = after(&k, g->file, g->off, 1, g->job);
            if (v < 9 || v > 18 || (v ^ g->job) & 1) return "the story gives a job of the other side";
            if (now[g->job] && now[g->job] != v) return "two states of one job gift differ";
            if (!now[g->job] && given >> v & 1) return "the story gives a job twice";
            now[g->job] = (uint8_t)v; given |= 1u << v; all |= 1u << g->job;
        }
        if (given != all) return "the story never gives one of the jobs";
    }
    /* jobs: Jobless, Memorist and the guests as they are; abilities are the same ones, slots and costs in their places, own commands untouched */
    uint64_t taught = 0, teaches = 0, stats = 0, stats2 = 0;
    for (int j = 0; j < w->njob; j++) {
        const job_t *b = &w->job[j];
        const int may = j >= 2 && j <= 18 && j != 13, before = k.seen;
        row_t row[LEVELS];
        for (int i = 0; i < LEVELS; i++) {
            const int at = 24 + 5 * i;
            const uint32_t t = after(&k, 0, b->off + (uint32_t)at + 2, 1, b->b[at + 2]), id = after(&k, 0, b->off + (uint32_t)at + 3, 2, be16(b->b + at + 3));
            if ((t == 3) != (b->b[at + 2] == 3) || !t != !b->b[at + 2]) return "a job level has another kind of reward";
            row[i] = (row_t){(uint8_t)t, (uint16_t)id};
            if (may) { taught += mix((uint64_t)b->b[at + 2] << 16 | be16(b->b + at + 3)); teaches += mix((uint64_t)t << 16 | id); }
        }
        if (k.seen != before) {  /* another order: the same rules hold for it */
            row_t sorted[LEVELS];
            memcpy(sorted, row, sizeof row);
            in_order(j, sorted);
            for (int i = 0; i < LEVELS; i++) if (sorted[i].type != row[i].type || sorted[i].id != row[i].id) return "a job learns something before what it needs for it";
        }
        uint64_t h = 0, g = 0;
        for (int i = 9; i < 16; i++) {  /* whose stats: a raised value counts as the least one */
            const uint8_t v = (uint8_t)after(&k, 0, b->off + (uint32_t)i, 1, b->b[i]), min = least(2, i);
            h = mix(h + (b->b[i] < min ? min : b->b[i])); g = mix(g + (v < min ? min : v));
        }
        stats += h; stats2 += g;
        const uint32_t mask = be32(b->b + 5), m2 = after(&k, 0, b->off + 5, 4, mask);
        if (m2 != mask && (!(m2 & WEAPON_BITS) || !(m2 & 0x70000) || !(m2 & 0x380000) || (m2 ^ mask) & ~(WEAPON_BITS | ARMOR_BITS))) return "a job cannot wear a weapon, a hat or clothes";
        if (!may && k.seen != before) return "a job that must stay has changed";
    }
    if (taught != teaches) return "an ability is missing";
    if (stats != stats2) return "stats that no job had";
    /* monsters */
    for (const enc_t *e = w->enc; e < w->enc + w->nenc; e++) {
        const uint32_t f = after(&k, e->file, e->off, 2, e->form);
        if (f == e->form) continue;
        if (f >= MAX_FORMS || !w->form[e->scn][f].ok || !w->form[e->scn][f].used || w->form[e->scn][f].stays || e->form >= MAX_FORMS || w->form[e->scn][e->form].stays || !w->form[e->scn][e->form].ok)
            return "a group of monsters is not one of this chapter";
        if (!fits(w->form[e->scn][e->form].level, w->form[e->scn][f].level, w->form[e->scn][e->form].early && !hard ? WILD_EARLY : WILD)) return "a group of monsters is too strong for its place";
    }
    uint8_t moved[MAX_RECORDS] = {0};
    for (int i = 0; i < NBOSS && w->bosses; i++) {  /* bosses: each once, where it may stand, with the numbers of that place */
        int n = -1;
        for (int q = 0; q < 3 && k_boss[i].at[q].form; q++) {
            const place_t *p = &w->place[i][q];
            const uint32_t id = after(&k, FORM_FILE, p->off, 2, p->id), x = after(&k, FORM_FILE, p->off + 2, 2, p->x), y = after(&k, FORM_FILE, p->off + 4, 2, p->y);
            uint16_t xy[2] = {p->x, p->y};
            int m = 0;
            while (m < NBOSS && k_boss[m].id != id) m++;
            if (m == NBOSS || !boss_fits(w, m == i ? 3 : (int)s->bosses, i, m) || (m != i && !s->bosses)) return "a boss stands where it must not";
            if (q && m != n) return "two states of one boss fight differ";
            if (m != i) boss_at(p, i, m, xy);
            if (x != xy[0] || y != xy[1]) return "a boss stands outside its place";
            n = m;
        }
        const mon_t *a = &w->mon[k_boss[i].id], *b = &w->mon[k_boss[n].id];
        if (moved[k_boss[n].id]++) return "a boss is there twice";
        for (int q = 0; q < 12; q++) { const int at = k_place_part[q][0], z = k_place_part[q][1]; if (after(&k, 0, b->off + (uint32_t)at, z, of(b->b + at, z)) != of(a->b + at, z)) return "a boss has not the numbers of its place"; }
        for (int q = 0; q < 4; q++) if (after(&k, 0, b->off + k_own_part[q], 1, b->b[k_own_part[q]]) != (n == i ? b->b[k_own_part[q]] : own_part(w, i, n, q))) return "a boss is too weak or too strong for its place";
    }
    for (int i = 0; i < w->nmon; i++) {
        const mon_t *m = &w->mon[i];
        if (moved[i]) continue;  /* (seen above) */
        const uint8_t *const at = k_loot, *const len = k_loot_len;
        uint32_t loot[7];
        if (!m->there) continue;
        for (int q = 0; q < 7; q++) {
            const uint32_t was = len[q] == 1 ? m->b[at[q]] : be16(m->b + at[q]), v = after(&k, 0, m->off + at[q], len[q], was);
            if (v != was && (!m->random || (len[q] == 2 && (!may_trade(w, was) || !may_trade(w, v))))) return "a monster has lost an item that is asked for";
            loot[q] = v;
        }
        for (int part = 0; part < 2; part++) {  /* what it leaves, what can be stolen: from a monster of similar level */
            const int from = part ? 5 : 0, to = part ? 7 : 5;
            int ok = same_loot(m, loot, from, to);
            for (const mon_t *q = w->mon; q < w->mon + w->nmon && !ok; q++) ok = q->there && q->random && same_loot(q, loot, from, to) && fits(m->b[0], q->b[0], 0);
            if (!ok) return "a monster has the items of a much weaker or stronger one";
        }
    }
    return k.seen == l->n ? NULL : "something changes that must stay";
}
void rando_list_free(rando_list *l) { free(l->p); *l = (rando_list){0}; }

uint64_t rando_digest(const rando_list *l) {
    uint64_t h = FNV0;
    for (const rando_patch *p = l->p; p < l->p + l->n; p++) {
        uint8_t n[2] = {p->len, 0}, v[4];
        for (int i = 0; i < p->len; i++) v[i] = (uint8_t)(p->now >> 8 * (p->len - 1 - i));
        h = fnv(fnv(fnv32(fnv(h, p->file, strlen(p->file) + 1), p->off), n, 2), v, p->len);
    }
    return h;
}
