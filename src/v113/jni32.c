/* Fake JNI for the 32-bit library: JNIEnv* = guest word holding the guest address of a table of 4-byte stub slots.
 * Java objects are small handles into a host table; array storage lives in guest memory (the game reads it directly).
 * The Java side is the 1.2.0 host's (src/runtime/jni.c) minus loadAsset and the cloud calls; 1.1.3 opens its OBB itself
 * (fopen of storage dir + getPackFileName, B44 1.1). */
#include "g32.h"
#include "proto_game.h"
#include "../runtime/font.h"
#include "../runtime/jobart.h"

#include <stdio.h>
#include <stdlib.h>
#ifndef _WIN32
#include <pthread.h>  /* Windows: win32.h */
#endif

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#include "../third_party/stb/stb_image.h"
#include "artkeep.h"
#include "testhooks.h"  /* test_getenv: compiled out of release builds (Fable 6.3) */

enum { J_CLASS = 1, J_STRING, J_BYTES, J_INTS, J_METHOD };
typedef struct jobj { int kind, len; char *str, *sig; gaddr data; int global; uint32_t born, idx; struct jobj *next; } jobj;
#define NJOBJ 65536
static jobj *g_jobjs[NJOBJ];
static uint32_t g_jnext = 1;
static long long g_jn_made, g_jn_bytes;  /* FFD_JNI_STATS: objects made / array bytes outstanding (review 3.1) */
static int g_jn_live;
/* Object lifetime (Fable review 3.1; as the 1.2.0 host, src/runtime/jni.c): every object but a method id is a local reference, freed
 * (guest data g_free, handle slot cleared) by jni32_frame() once it is not global and older than JNI_KEEP_FRAMES. FFD_JNI_POISON=1
 * (test): fill instead of free and keep it. Handles are handed out round-robin, so a freed one comes back only after 65,535 others. */
#define JNI_KEEP_FRAMES 60
static pthread_mutex_t g_jlock = PTHREAD_MUTEX_INITIALIZER;
static jobj *g_jlocals;
static uint32_t g_jframe;

static int g_jmain_set;
static __thread int t_jmain;  /* set on the thread of the first JNI object (the game's main / render thread) */
static uint32_t jnew(int kind) {
    jobj *o = calloc(1, sizeof *o);
    o->kind = kind;
    pthread_mutex_lock(&g_jlock);  /* the slot search, g_jnext and the list together (review 3.1 follow-up: JNI from two threads) */
    static int stats = -1, told[8];
    if (stats < 0) stats = getenv("FFD_JNI_STATS") && *getenv("FFD_JNI_STATS") == '1';
    if (!g_jmain_set) { g_jmain_set = 1; t_jmain = 1; }
    if (stats && !t_jmain && kind < 8 && !told[kind]++)  /* a local ref on another thread ages by render frames */
        g32_log("jnistats: JNI object kind %d made on a thread other than the main one\n", kind);
    for (uint32_t tries = 0; tries < NJOBJ; tries++, g_jnext = g_jnext % (NJOBJ - 1) + 1)
        if (!g_jobjs[g_jnext]) {
            o->idx = g_jnext;
            g_jobjs[g_jnext] = o;
            o->born = g_jframe;
            g_jn_made++; g_jn_live++;
            if (kind != J_METHOD) { o->next = g_jlocals; g_jlocals = o; }
            uint32_t h = g_jnext << 4;
            g_jnext = g_jnext % (NJOBJ - 1) + 1;  /* Fable R.2: wrap here too (after 65535 the next search started at 65536, one past) */
            pthread_mutex_unlock(&g_jlock);
            return h;
        }
    pthread_mutex_unlock(&g_jlock);
    g32_fatal("JNI object table full");
}
static long long jsize(const jobj *o) { return o->kind == J_BYTES ? o->len + 1LL : o->kind == J_INTS ? 4LL * (o->len + 1) : 0; }
void jni32_frame(void) {
    static int poison = -1;
    if (poison < 0) poison = test_getenv("FFD_JNI_POISON") && *test_getenv("FFD_JNI_POISON") == '1';
    pthread_mutex_lock(&g_jlock);
    g_jframe++;
    for (jobj **pp = &g_jlocals; *pp;) {
        jobj *o = *pp;
        if (o->global || g_jframe - o->born <= JNI_KEEP_FRAMES) { pp = &o->next; continue; }
        *pp = o->next;
        g_jn_live--;
        g_jn_bytes -= jsize(o);
        if (poison) {
            if (o->data && o->kind != J_STRING) memset(G2H(o->data), 0xdb, (size_t)jsize(o));
            if (o->data && o->kind == J_STRING) memset(G2H(o->data), 0xdb, (size_t)o->len);
            continue;
        }
        if (o->data) g_free(o->data);
        g_jobjs[o->idx] = NULL;
        free(o->str); free(o->sig); free(o);
    }
    pthread_mutex_unlock(&g_jlock);
}
static jobj *J(uint32_t h) {
    jobj *o = (h & 15) == 0 && (h >> 4) < NJOBJ ? g_jobjs[h >> 4] : NULL;
    if (!o) g32_fatal("bad JNI handle %#x", h);
    return o;
}
static uint32_t jstring(const char *s) {
    uint32_t h = jnew(J_STRING);
    J(h)->str = strdup(s);
    J(h)->len = (int)strlen(s);
    J(h)->data = g_strdup(s);
    return h;
}
/* cap > n: the guest block is cap bytes whatever n is. Host paths (getDataPathBytes, getStoragePath*, getPackFileName) differ in length
 * per platform and folder; since these arrays are freed (jni32_frame), a length that falls in another size class of the guest heap
 * changed which freed blocks later allocations reuse, and so every guest pointer after it (route113 hashes: Mac /Users/... paths vs
 * Linux / Windows; a longer data folder on Linux gave the Mac hashes exactly). A fixed JPATH_CAP block keeps the heap layout the same
 * for any path up to the host buffers' 1023 chars. */
#define JPATH_CAP 1024
static uint32_t jbytes_cap(const void *p, int n, int cap) {
    if (cap < n + 1) cap = n + 1;
    uint32_t h = jnew(J_BYTES);
    J(h)->len = n;
    J(h)->data = g_malloc((uint32_t)cap);
    pthread_mutex_lock(&g_jlock);
    g_jn_bytes += n + 1;  /* the stats count what jsize() takes back off */
    pthread_mutex_unlock(&g_jlock);
    if (p) memcpy(G2H(J(h)->data), p, (size_t)n);
    gst8(J(h)->data + (uint32_t)n, 0);
    return h;
}
static uint32_t jbytes(const void *p, int n) { return jbytes_cap(p, n, n + 1); }
static uint32_t jpath(const char *s) { return jbytes_cap(s, (int)strlen(s), JPATH_CAP); }
static uint32_t jints(int n) {
    uint32_t h = jnew(J_INTS);
    J(h)->len = n;
    J(h)->data = g_calloc((uint32_t)n + 1, 4);
    pthread_mutex_lock(&g_jlock);
    g_jn_bytes += 4LL * (n + 1);
    pthread_mutex_unlock(&g_jlock);
    return h;
}
uint32_t g32_heap_top_used(void);
int g32_mutex_count(void), g32_thread_count(void);
void jni32_stats_log(int frame) {
    g32_log("jnistats: frame %d handles live %d made %lld outstanding array-bytes %lld (%.1f MB) guest-heap %.1f MB mutexes %d/256 threads %d/32\n", frame,
            g_jn_live, g_jn_made, g_jn_bytes, g_jn_bytes / 1048576.0, g32_heap_top_used() / 1048576.0, g32_mutex_count(), g32_thread_count());
}
static char g_files_dir[1024], g_obb_dir[1024], g_obb_name[256], g_res_dir[1024];
static int g_language = 1;
static uint32_t g_activity_class;

static uint32_t bytes_of_file(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint32_t h = jbytes(NULL, (int)n);
    if (fread(G2H(J(h)->data), 1, (size_t)n, f) != (size_t)n) g32_log("[java] short read %s\n", path);
    fclose(f);
    return h;
}
static uint32_t load_texture(uint32_t png) {  /* int[] {w, h, ARGB...} as Bitmap.getPixels (see jni.c) */
    int w = 0, h = 0;
    void *held = NULL;
    artkeep_key key;
    jobj *p = png ? J(png) : NULL;
    if (p) artkeep_key_bytes(&key, G2H(p->data), (size_t)p->len);
    const uint8_t *px = p ? artkeep_png(&key, G2H(p->data), (size_t)p->len, &w, &h, &held) : NULL;
    if (!px) {
        uint32_t o = jints(3);
        gst32(J(o)->data, 1);
        gst32(J(o)->data + 4, 1);
        return o;
    }
    uint32_t o = jints(w * h + 2);
    uint32_t *d = G2H(J(o)->data);
    d[0] = (uint32_t)w;
    d[1] = (uint32_t)h;
    for (int i = 0; i < w * h; i++) {
        const uint8_t *q = px + 4 * i;
        d[i + 2] = (uint32_t)q[3] << 24 | (uint32_t)q[0] << 16 | (uint32_t)q[1] << 8 | q[2];
    }
    artkeep_give_back(held);
    jobart_pixels(d + 2, w, h);  /* a job worn by a hero of the other side */
    return o;
}

/* Name entry (B48 item 16: MtxTextInputControl StartInput -> createEditText(String, 6), Update polls isEditTextExec, then getEditText), the
 * 1.2.0 jni.c protocol: a host with a text box (main_win.c: the shared host/textbox.c) sets jni_edit_open; the box is open (isEditTextExec
 * true) until it calls jni_edit_close(text or NULL = Cancel = the default). Without a box (headless proto) the old stub stays: "Sol" unless
 * FFD_NAME is set (route gates byte-identical). */
static char g_edit_text[256] = "Sol", g_edit_def[256];
static int g_edit_exec;
void (*jni_edit_open)(const char *def, int max_len);
static void create_edit_text(jobj *def, int max_len) {
    const char *name = getenv("FFD_NAME");
    snprintf(g_edit_def, sizeof g_edit_def, "%s", def && def->str ? def->str : "");
    if (jni_edit_open && !name) {
        g_edit_exec = 1;
        g32_log("[java] createEditText(\"%s\", %d): text box open\n", g_edit_def, max_len);
        jni_edit_open(g_edit_def, max_len);
        return;
    }
    snprintf(g_edit_text, sizeof g_edit_text, "%s", name ? name : "Sol");
    g32_log("[java] createEditText(\"%s\", %d) -> \"%s\"\n", g_edit_def, max_len, g_edit_text);
}
void jni_edit_close(const char *result) {
    if (!g_edit_exec) return;
    snprintf(g_edit_text, sizeof g_edit_text, "%s", result ? result : g_edit_def);
    g_edit_exec = 0;
    g32_log("[java] text box %s -> \"%s\"\n", result ? "OK" : "cancelled", g_edit_text);
}

typedef union { uint64_t i; double d; } jv;
static jv java_call(const char *name, const char *sig, jv *a) {
    jv r = {0};
    if (!strcmp(name, "getDataPathBytes")) r.i = jpath(saves_dir_for_game(0, g_files_dir));
    else if (!strcmp(name, "getStoragePathBytes") || !strcmp(name, "getStoragePath")) r.i = jpath(saves_dir_for_game(1, g_obb_dir));
    else if (!strcmp(name, "getPackFileName")) r.i = jpath(g_obb_name);
    else if (!strcmp(name, "getLanguage")) r.i = (uint64_t)g_language;
    else if (!strcmp(name, "getTotalMemory") || !strcmp(name, "getMaxMemory")) r.i = 512ull << 20;
    else if (!strcmp(name, "getFreeMemory")) r.i = 256ull << 20;
    else if (!strcmp(name, "getKeyEvent")) { cui113_tick(); r.i = 0; }  /* MainScene::Run, every frame: padui_tick (the key-word tick) */
    else if (!strcmp(name, "assignBackButton")) r.i = 0;
    else if (!strcmp(name, "createEditText")) create_edit_text(a[0].i ? J((uint32_t)a[0].i) : NULL, (int)a[1].i);
    else if (!strcmp(name, "isEditTextExec")) r.i = (uint64_t)g_edit_exec;
    else if (!strcmp(name, "getEditText")) r.i = jstring(g_edit_text);  /* never null: native code measures it */
    else if (!strcmp(name, "CreateUUID")) r.i = jbytes("00000000-0000-4000-8000-000000000000", 36);
    else if (!strcmp(name, "GetVersionCode")) r.i = jbytes("1.1.3", 5);
    else if (!strcmp(name, "GetBinaryCode")) r.i = jbytes("0", 1);
    else if (!strcmp(name, "GetFileCode")) { int b = 0; for (const char *p = "8162547865"; *p; p++) b += *p; r.i = (uint64_t)(int64_t)(int8_t)b; }
    else if (!strcmp(name, "GetResourceDLCount") || !strcmp(name, "GetResourceLDCountMax") || !strcmp(name, "GetFileCheckCount") ||
             !strcmp(name, "GetFileCheckMax")) r.i = 0;
    else if (!strcmp(name, "loadTexture")) r.i = load_texture((uint32_t)a[0].i);
    else if (!strcmp(name, "loadRawResourceBuffer")) {
        static const char *raw[] = {"person.anmb2", "r_chocobo.png", "moogle.png"};
        int i = (int)a[0].i;
        if (i >= 0 && i < 3) { char p[1100]; snprintf(p, sizeof p, "%s/%s", g_res_dir, raw[i]); r.i = bytes_of_file(p); }
    } else if (!strcmp(name, "getFontHeight")) r.i = (uint64_t)(int64_t)font_height((float)a[0].d);
    else if (!strcmp(name, "drawFont")) {
        jobj *s = a[0].i ? J((uint32_t)a[0].i) : NULL;
        int cell = (int)a[1].i, h = font_height((float)a[2].d);
        if (cell > 0 && h > cell) h = cell;
        if (h < 1) h = 1;
        uint32_t o = jints(h * h + 2);
        font_draw_game(s && s->str ? s->str : "", s ? s->len : 0, (float)a[2].d, cell, G2H(J(o)->data), h * h + 2);
        r.i = o;
    } else if (!strcmp(name, "IsResourceDLSuccess")) r.i = 1;
    else if (!strncmp(name, "IsResourceDL", 12) || !strcmp(name, "IsFileCheckExec") || !strcmp(name, "isConnecting") ||
             !strcmp(name, "isConnectSuccess")) r.i = 0;
    else if (!strcmp(name, "playSound") || !strcmp(name, "stopSound") || !strcmp(name, "webTo") || !strcmp(name, "http2data") ||
             !strcmp(name, "http2data_c")) r.i = 0;
    else {
        static char seen[64][48];
        static int nseen;
        int known = 0;
        for (int i = 0; i < nseen; i++) if (!strcmp(seen[i], name)) known = 1;
        if (!known && nseen < 64) { snprintf(seen[nseen++], 48, "%s", name); g32_log("[java] %s%s: no host version yet (returns 0)\n", name, sig); }
    }
    return r;
}

/* ------------------------------------------------------------------ JNIEnv */
static gaddr g_table, g_env;

static void read_args(const char *sig, g32va *v, gaddr jvalues, jv *out) {
    int n = 0;
    for (const char *p = sig + 1; *p && *p != ')'; n++) {
        char t = *p;
        while (*p == '[') p++;
        if (*p == 'L') p = strchr(p, ';') + 1; else p++;
        if (t == '[' || t == 'L') t = 'L';
        if (jvalues) {
            gaddr s = jvalues + 8u * (uint32_t)n;
            if (t == 'F') { uint32_t u = gld32(s); float f; memcpy(&f, &u, 4); out[n].d = f; }
            else if (t == 'D') { uint64_t u = gld32(s) | (uint64_t)gld32(s + 4) << 32; memcpy(&out[n].d, &u, 8); }
            else if (t == 'J') out[n].i = gld32(s) | (uint64_t)gld32(s + 4) << 32;
            else out[n].i = gld32(s);
        } else if (t == 'F' || t == 'D') out[n].d = g32va_double(v);  /* floats are promoted to double */
        else if (t == 'J') out[n].i = g32va_u64(v);
        else out[n].i = g32va_u32(v);
    }
}
static void set_ret(g32 *c, const char *sig, jv r) {
    char rt = strchr(sig, ')')[1];
    if (rt == 'F') g32_retf(c, (float)r.d);
    else if (rt == 'D') g32_retd(c, r.d);
    else if (rt == 'J') g32_ret64(c, r.i);
    else if (rt == 'Z' || rt == 'B') g32_ret(c, (uint32_t)(r.i & 0xff));
    else g32_ret(c, (uint32_t)r.i);
}
static void static_call(g32 *c, int mode) {  /* (env, clazz, methodID, ...): 0 varargs, 1 va_list, 2 jvalue[] */
    jobj *m = J(R(2));
    if (m->kind != J_METHOD) g32_fatal("CallStatic*Method with a bad method id");
    jv args[16] = {{0}};
    g32va v;
    if (mode == 0) g32va_regs(&v, c, 3);
    else if (mode == 1) g32va_list(&v, R(3));
    read_args(m->sig, &v, mode == 2 ? R(3) : 0, args);
    jv r = java_call(m->str, m->sig, args);
    set_ret(c, m->sig, r);
}
static void jni_call_static(g32 *c) { static_call(c, 0); }
static void jni_call_static_v(g32 *c) { static_call(c, 1); }
static void jni_call_static_a(g32 *c) { static_call(c, 2); }
static void jni_find_class(g32 *c) {
    if (strstr(gstr(R(1)), "MainActivity")) { g32_ret(c, g_activity_class); return; }
    uint32_t h = jnew(J_CLASS);
    J(h)->str = strdup(gstr(R(1)));
    g32_ret(c, h);
}
static void jni_get_static_method_id(g32 *c) {  /* one id per method, as real JNI */
    static uint32_t ids[256];
    static int nids;
    const char *nm = gstr(R(2)), *sg = gstr(R(3));
    for (int i = 0; i < nids; i++) if (!strcmp(J(ids[i])->str, nm) && !strcmp(J(ids[i])->sig, sg)) { g32_ret(c, ids[i]); return; }
    uint32_t h = jnew(J_METHOD);
    J(h)->str = strdup(nm);
    J(h)->sig = strdup(sg);
    if (nids < 256) ids[nids++] = h;
    g32_ret(c, h);
}
static void jni_zero(g32 *c) { g32_ret(c, 0); }
static void jni_identity(g32 *c) { g32_ret(c, R(1)); }
static void jni_new_local_ref(g32 *c) {
    pthread_mutex_lock(&g_jlock);
    if (R(1) && !J(R(1))->global) J(R(1))->born = g_jframe;
    pthread_mutex_unlock(&g_jlock);
    g32_ret(c, R(1));
}
static void jni_new_global_ref(g32 *c) {
    pthread_mutex_lock(&g_jlock);
    if (R(1)) J(R(1))->global++;
    pthread_mutex_unlock(&g_jlock);
    g32_ret(c, R(1));
}
static void jni_delete_global_ref(g32 *c) {
    pthread_mutex_lock(&g_jlock);
    if (R(1) && J(R(1))->global > 0 && --J(R(1))->global == 0) J(R(1))->born = g_jframe;
    pthread_mutex_unlock(&g_jlock);
}
static void jni_void(g32 *c) { (void)c; }
static void jni_new_string_utf(g32 *c) { g32_ret(c, jstring(gstr(R(1)))); }
static void jni_string_utf_len(g32 *c) { g32_ret(c, (uint32_t)J(R(1))->len); }
static void jni_string_utf_chars(g32 *c) { if (R(2)) gst8(R(2), 0); g32_ret(c, J(R(1))->data); }
static void jni_array_len(g32 *c) { g32_ret(c, R(1) ? (uint32_t)J(R(1))->len : 0); }
static void jni_array_elems(g32 *c) { if (R(2)) gst8(R(2), 0); g32_ret(c, R(1) ? J(R(1))->data : 0); }
static void jni_new_byte_array(g32 *c) { g32_ret(c, jbytes(NULL, (int)R(1))); }
static void jni_new_int_array(g32 *c) { g32_ret(c, jints((int)R(1))); }
/* Get/Set<Type>ArrayRegion(env, array, start, len, buf): buf is the 5th argument (stack) */
static void jni_get_byte_region(g32 *c) { memcpy(G2H(g32_arg(c, 4)), (uint8_t *)G2H(J(R(1))->data) + R(2), R(3)); }
static void jni_set_byte_region(g32 *c) { memcpy((uint8_t *)G2H(J(R(1))->data) + R(2), G2H(g32_arg(c, 4)), R(3)); }
static void jni_get_int_region(g32 *c) { memcpy(G2H(g32_arg(c, 4)), (uint8_t *)G2H(J(R(1))->data) + 4 * R(2), 4 * R(3)); }
static void jni_set_int_region(g32 *c) { memcpy((uint8_t *)G2H(J(R(1))->data) + 4 * R(2), G2H(g32_arg(c, 4)), 4 * R(3)); }
static void jni_unimpl(g32 *c) { const char *n = g32_stub_name(R(15) - 4); g32_fatal("JNI function not implemented: %s (lr %#x)", n ? n : "?", R(14)); }

void jni32_set_language(int lang) { g_language = lang; }  /* before jni32_init; FFD_LANG still wins there */

const char *jni32_files_dir(void) { return g_files_dir; }

void jni32_init(const char *files_dir, const char *obb_dir, const char *obb_name, const char *raw_dir) {
    snprintf(g_files_dir, sizeof g_files_dir, "%s", files_dir);
    snprintf(g_obb_dir, sizeof g_obb_dir, "%s", obb_dir);
    snprintf(g_obb_name, sizeof g_obb_name, "%s", obb_name);
    snprintf(g_res_dir, sizeof g_res_dir, "%s", raw_dir);
    if (getenv("FFD_LANG")) g_language = atoi(getenv("FFD_LANG"));
    font_language = g_language;
    g_activity_class = jnew(J_CLASS);
    J(g_activity_class)->global = 1;  /* the host's own */
    J(g_activity_class)->str = strdup("MainActivity");
    g_table = g_data_alloc(4 * 240, 4);
    for (int i = 0; i < 240; i++) {
        char n[32];
        snprintf(n, sizeof n, "jni slot %d", i);
        gst32(g_table + 4 * i, g32_stub(jni_unimpl, strdup(n)));
    }
#define SLOT(i, f) gst32(g_table + 4 * (i), g32_stub(f, #f))
    SLOT(4, jni_zero);
    SLOT(6, jni_find_class);
    SLOT(15, jni_zero);
    SLOT(16, jni_void);
    SLOT(17, jni_void);
    SLOT(21, jni_new_global_ref);
    SLOT(22, jni_delete_global_ref);
    SLOT(23, jni_void);                 /* DeleteLocalRef: the object goes JNI_KEEP_FRAMES after it was made (jni32_frame) */
    SLOT(25, jni_new_local_ref);
    SLOT(26, jni_zero);
    SLOT(31, jni_identity);
    SLOT(113, jni_get_static_method_id);
    for (int t = 0; t < 10; t++) {
        SLOT(114 + 3 * t, jni_call_static);
        SLOT(115 + 3 * t, jni_call_static_v);
        SLOT(116 + 3 * t, jni_call_static_a);
    }
    SLOT(167, jni_new_string_utf);
    SLOT(168, jni_string_utf_len);
    SLOT(169, jni_string_utf_chars);
    SLOT(170, jni_void);
    SLOT(171, jni_array_len);
    SLOT(176, jni_new_byte_array);
    SLOT(179, jni_new_int_array);
    SLOT(184, jni_array_elems);
    SLOT(187, jni_array_elems);
    SLOT(192, jni_void);
    SLOT(195, jni_void);
    SLOT(200, jni_get_byte_region);
    SLOT(203, jni_get_int_region);
    SLOT(208, jni_set_byte_region);
    SLOT(211, jni_set_int_region);
    SLOT(222, jni_array_elems);
    SLOT(223, jni_void);
    SLOT(228, jni_zero);
    g_env = g_data_alloc(4, 4);
    gst32(g_env, g_table);
}
gaddr jni32_env(void) { return g_env; }
gaddr jni32_activity(void) { return g_activity_class; }
