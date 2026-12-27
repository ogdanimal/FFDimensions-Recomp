/* What the menu pages around the portraits share (abilpage.c, equippage.c, magicpage.c; M, 0.9.3): each of those files is built once per engine. */
#ifndef FFD_PORTPAGE_H
#define FFD_PORTPAGE_H
#define O(id) cui_off(id)
#define U32(v) ((uint64_t)(uint32_t)(int32_t)(v))

/* a member's record (the same in both versions) */
enum { MEM_ID = 0x30, MEM_HP = 0x118, MEM_ERR = 0x120, MEM_HPMAX = 0x1f0 };

static inline int s16(uint64_t a) { return (int16_t)cui_rd16(a); }
static inline uint64_t game_of(void) { uint64_t a = cui_rd_ptr(cui_img(CUI_IMG_MYAPPLET)); return a ? cui_rd_ptr(a) : 0; }

/* a guest call from inside a hook, its stack arguments below the hooked call's own */
static inline uint64_t call(cui_hook_t c, int fn, int n, const uint64_t *a) {
    const uint64_t sp = cui_hook_sp(c);
    cui_hook_set_sp(c, (sp - 0x80) & ~(uint64_t)15);
    const uint64_t r = cui_call_nested(c, fn, n, a);
    cui_hook_set_sp(c, sp);
#ifdef FFD_V113
    return (uint32_t)r;  /* a 1.1.3 call gives r1:r0 */
#else
    return r;
#endif
}

/* a string wider than its room: smaller, never cut (room: from its own x); 1 = gl1_text_fit is on, to be put off after the string */
static inline int name_fit(cui_hook_t c, uint64_t str, int room) {
    const int w = str ? cui_str_width(c, str) : 0;
    if (w <= room) return 0;
    gl1_text_fit((float)room / (float)w, (float)room / (float)w, 0);
    return 1;
}

/* DrawStringMultiLine(gc, str w1, ..) comes now: the bottom window's text (big: the game's size is 16) */
static inline void low_text(cui_hook_t c, int big) {
    const char *s = cui_hook_arg(c, 1) ? cui_cstr(cui_hook_arg(c, 1)) : NULL;
    if (s && *s) portraits_low_next(big ? 2 : 1);  /* (it leaves early without a text) */
}

/* the picture of this member and how it is shown: grey when down, darker when HP is low */
static inline int page_state(uint64_t mem, int *ko, int *low) {
    const int hp = (int)cui_rd32(mem + MEM_HP), hpmax = (int)cui_rd32(mem + MEM_HPMAX);
    *ko = hp == 0 || (cui_rd8(mem + MEM_ERR) & 0x80); *low = !*ko && hp <= hpmax / 8;
    return (int)cui_rd8(mem + MEM_ID);
}
/* the hero's face in the middle (mid_px) of the page's top window, sx units aside while the window slides */
static inline int page_face(uint64_t mem, float sx, float mid_px) {
    int ko, low;
    const int id = page_state(mem, &ko, &low);
    return portraits_hero_face(id, ko, low, PT_AB_FACE_X + sx, PT_AB_FACE_Y, mid_px);
}
#endif
