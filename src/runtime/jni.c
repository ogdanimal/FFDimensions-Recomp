/* Fake JNI: a JNIEnv whose function table is host thunks, and host versions of the Java methods
#define _GNU_SOURCE
 * the native code calls on MainActivity (see docs/RECOMP-PLAN.md, "The Java side"). */
#include "obbfile.h"
#include "win32.h"  /* pthread mutex on Windows; before runtime.h */
#include "imports.h"
#include "font.h"
#ifndef _WIN32
#include <pthread.h>  /* Windows: win32.h */
#endif

#include <stdio.h>
#include <stdlib.h>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#include "../third_party/stb/stb_image.h"
#include "artkeep.h"
#include "jobart.h"
#include "overlay.h"
#include "testhooks.h"  /* test_getenv: compiled out of release builds (Fable 6.3) */

/* ------------------------------------------------------------------ Java objects */

enum { J_CLASS = 1, J_STRING, J_BYTES, J_INTS, J_METHOD };
typedef struct jobj {
    int kind;
    int len;
    char *str;           /* class name, string, method name */
    char *sig;           /* method signature */
    uint8_t *data;       /* array storage */
    int global;          /* NewGlobalRef count (the host's own objects: 1) */
    uint32_t born;       /* the frame it was made in (or last let go as a global) */
    struct jobj *next;   /* g_jlocals */
} jobj;

/* Object lifetime (Fable review 3.1: nothing was ever freed, ~7 MB per battle + map load). As real JNI: an object the native code gets
 * is a local reference that dies when the top-level call returns, unless it was made global (NewGlobalRef). Here every object but a
 * method id goes on g_jlocals with the frame it was made in; jni_frame() (once per host frame, src/host/game.c) frees what is not global
 * and older than JNI_KEEP_FRAMES. The delay covers reads right after DeleteLocalRef / Release*Elements (ART frees only at a later GC).
 * FFD_JNI_POISON=1 (test): fill such objects with 0xdb and keep them, so a later read shows up in the route gates. */
#define JNI_KEEP_FRAMES 60
static pthread_mutex_t g_jlock = PTHREAD_MUTEX_INITIALIZER;  /* JNI calls may come from a game thread */
static jobj *g_jlocals;
static uint32_t g_jframe;
static long long g_jn_live, g_jn_bytes;  /* FFD_JNI_STATS: objects and array bytes outstanding */
static jobj *jnew(int kind) {
    jobj *o = calloc(1, sizeof *o);
    o->kind = kind;
    pthread_mutex_lock(&g_jlock);
    static int stats = -1, told[8], main_set;
    static __thread int t_main;  /* set on the thread of the first JNI object (the game's main / render thread) */
    if (stats < 0) stats = getenv("FFD_JNI_STATS") && *getenv("FFD_JNI_STATS") == '1';
    if (!main_set) { main_set = 1; t_main = 1; }
    if (stats && !t_main && kind < 8 && !told[kind]++)  /* a local ref on another thread ages by render frames */
        rt_log("jnistats: JNI object kind %d made on a thread other than the main one\n", kind);
    o->born = g_jframe;
    g_jn_live++;
    if (kind != J_METHOD) { o->next = g_jlocals; g_jlocals = o; }  /* method ids live for the whole run */
    pthread_mutex_unlock(&g_jlock);
    return o;
}
static long long jsize(const jobj *o) { return o->kind == J_BYTES ? o->len + 1LL : o->kind == J_INTS ? 4LL * (o->len + 1) : 0; }
void jni_frame(void) {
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
        if (poison) {  /* kept, but anything still reading it gets 0xdb */
            if (o->data) memset(o->data, 0xdb, (size_t)jsize(o));
            if (o->str) memset(o->str, 0xdb, strlen(o->str));
            continue;
        }
        free(o->data); free(o->str); free(o->sig); free(o);
    }
    pthread_mutex_unlock(&g_jlock);
}
static jobj *jstring(const char *s) { jobj *o = jnew(J_STRING); o->str = strdup(s); o->len = (int)strlen(s); return o; }
static jobj *jbytes(const void *p, int n) {
    jobj *o = jnew(J_BYTES);
    o->len = n;
    o->data = malloc((size_t)n + 1);
    pthread_mutex_lock(&g_jlock);
    g_jn_bytes += n + 1;
    pthread_mutex_unlock(&g_jlock);
    if (p) memcpy(o->data, p, (size_t)n);
    o->data[n] = 0;
    return o;
}
static jobj *jints(int n) { jobj *o = jnew(J_INTS); o->len = n; o->data = calloc((size_t)n + 1, 4); pthread_mutex_lock(&g_jlock); g_jn_bytes += 4LL * (n + 1); pthread_mutex_unlock(&g_jlock); return o; }
void jni_stats_log(int frame) { rt_log("jnistats: frame %d objects %lld array-bytes %lld (%.1f MB) outstanding\n", frame, g_jn_live, g_jn_bytes, g_jn_bytes / 1048576.0); }
#define J(x) ((jobj *)(uintptr_t)(x))
#define U(p) ((uint64_t)(uintptr_t)(p))

/* ------------------------------------------------------------------ the Java side */

static char g_files_dir[1024] = "./ffd-data/files", g_storage_dir[1024] = "./ffd-data/storage";
static char g_res_dir[1024] = "./orig/raw";
static char g_obb_path[1024] = "./orig/assets/main.obb";
static int g_language = 1;  /* 0 ja, 1 en, 2 fr, ... (MainActivity.language) */

void jni_set_obb(const char *obb) { snprintf(g_obb_path, sizeof g_obb_path, "%s", obb); ov_boot(obb); }

/* MainActivity.loadAsset(offset, size): raw bytes of assets/main.obb */
static jobj *load_asset(int64_t off, int64_t size) {
    FILE *f = obbfile_open(g_obb_path);
    if (!f) { rt_log("[java] loadAsset: cannot open %s\n", g_obb_path); return NULL; }
    jobj *o = jbytes(NULL, (int)size);
    fseek(f, (long)off, SEEK_SET);
    size_t got = fread(o->data, 1, (size_t)size, f);
    obbfile_close(f);
    ov_apply(off, o->data, got);  /* a run with Dimensional Shuffle */
    if (got != (size_t)size) rt_log("[java] loadAsset(%lld, %lld): short read %zu\n", (long long)off, (long long)size, got);
    return o;
}

/* MainActivity.getResourceMask(): byte sum of RES_KEY, the XOR key of main.obb */
static int resource_mask(void) {
    int b = 0;
    for (const char *p = "8162547865"; *p; p++) b += *p;
    return (int8_t)b;
}

const char *jni_files_dir(void) { return g_files_dir; }

void jni_set_paths(const char *files, const char *storage, const char *res) {
    snprintf(g_files_dir, sizeof g_files_dir, "%s", files);
    snprintf(g_storage_dir, sizeof g_storage_dir, "%s", storage);
    snprintf(g_res_dir, sizeof g_res_dir, "%s", res);
}

static jobj *bytes_of_file(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    jobj *o = jbytes(NULL, (int)n);
    if (fread(o->data, 1, (size_t)n, f) != (size_t)n) n = 0;
    fclose(f);
    return o;
}

/* MainActivity.loadTexture(byte[] png) -> int[] {w, h, ARGB pixels...} like Bitmap.getPixels:
 * non-premultiplied 0xAARRGGBB. The game reads the first pixel of each ICP image as a channel-order
 * marker, so the decode has to be exact. */
static jobj *load_texture(jobj *png) {
    int w = 0, h = 0;
    void *held = NULL;
    artkeep_key key;
    if (png) artkeep_key_bytes(&key, png->data, (size_t)png->len);
    const uint8_t *px = png ? artkeep_png(&key, png->data, (size_t)png->len, &w, &h, &held) : NULL;
    if (!px) {
        rt_log("[java] loadTexture: decode failed (%s)\n", stbi_failure_reason());
        jobj *o = jints(3);
        ((int32_t *)o->data)[0] = 1;
        ((int32_t *)o->data)[1] = 1;
        return o;
    }
    jobj *o = jints(w * h + 2);
    uint32_t *d = (uint32_t *)o->data;
    d[0] = (uint32_t)w;
    d[1] = (uint32_t)h;
    for (int i = 0; i < w * h; i++) {
        const uint8_t *p = px + 4 * i;
        d[i + 2] = (uint32_t)p[3] << 24 | (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2];
    }
    artkeep_give_back(held);
    jobart_pixels(d + 2, w, h);  /* a job worn by a hero of the other side */
    return o;
}

/* Back key (MainActivity.onKeyDown / getKeyEvent / assignBackButton): a press sets bit 1 only while the
 * game has the button assigned; getKeyEvent returns and clears; unassigning drops a pending press. */
static int g_key_event, g_key_assign;

void jni_press_back(void) {
    if (g_key_assign) g_key_event |= 2;
    rt_log("[java] back key%s\n", g_key_assign ? "" : " (not assigned, dropped)");
}

/* Name entry (createEditText / isEditTextExec / getEditText), as MainActivity does it: an AlertDialog with an
 * EditText (max_len UTF-16 units), OK = its text, Cancel or a tap outside = the default. isEditTextExec is true
 * while the box is open; getEditText is never null (native code strlen()s it). */
static char g_edit_text[256], g_edit_def[256];
static int g_edit_exec;
void (*jni_edit_open)(const char *def, int max_len);

static void create_edit_text(jobj *def, int max_len) {
    const char *name = getenv("FFD_NAME");
    snprintf(g_edit_def, sizeof g_edit_def, "%s", def && def->str ? def->str : "");
    if (jni_edit_open && !name) {
        g_edit_exec = 1;
        rt_log("[java] createEditText(\"%s\", %d): text box open\n", g_edit_def, max_len);
        jni_edit_open(g_edit_def, max_len);
        return;
    }
    snprintf(g_edit_text, sizeof g_edit_text, "%s", name ? name : g_edit_def);
    rt_log("[java] createEditText(\"%s\", %d) -> \"%s\"\n", g_edit_def, max_len, g_edit_text);
}

void jni_edit_close(const char *result) {
    if (!g_edit_exec) return;
    snprintf(g_edit_text, sizeof g_edit_text, "%s", result ? result : g_edit_def);
    g_edit_exec = 0;
    rt_log("[java] text box %s -> \"%s\"\n", result ? "OK" : "cancelled", g_edit_text);
}

typedef union { uint64_t i; double d; } jv;

static jv java_call(const char *name, const char *sig, jv *a, int n) {
    jv r = {0};
    (void)sig; (void)n;
    if (!strcmp(name, "getDataPathBytes")) { const char *p = saves_dir_for_game(0, g_files_dir); r.i = U(jbytes(p, (int)strlen(p))); }
    else if (!strcmp(name, "getStoragePathBytes")) { const char *p = saves_dir_for_game(1, g_storage_dir); r.i = U(jbytes(p, (int)strlen(p))); }
    else if (!strcmp(name, "getPackFileName")) { char p[1100]; snprintf(p, sizeof p, "main.obb"); r.i = U(jbytes(p, (int)strlen(p))); }
    else if (!strcmp(name, "getLanguage")) r.i = (uint64_t)g_language;
    else if (!strcmp(name, "getTotalMemory") || !strcmp(name, "getMaxMemory")) r.i = 512ull << 20;
    else if (!strcmp(name, "getFreeMemory")) r.i = 256ull << 20;
    else if (!strcmp(name, "getKeyEvent")) { r.i = (uint64_t)g_key_event; g_key_event = 0; padui_tick(); }  /* once per logic tick */
    else if (!strcmp(name, "assignBackButton")) { g_key_assign = (int)a[0].i != 0; if (!g_key_assign) g_key_event = 0; }
    else if (!strcmp(name, "createEditText")) create_edit_text(J(a[0].i), (int)a[1].i);
    else if (!strcmp(name, "getEditText")) r.i = U(jstring(g_edit_text));  /* never null: native code strlen()s it */
    else if (!strcmp(name, "CreateUUID")) r.i = U(jbytes("00000000-0000-4000-8000-000000000000", 36));
    else if (!strcmp(name, "GetVersionCode")) r.i = U(jbytes("1.2.0", 5));
    else if (!strcmp(name, "GetBinaryCode")) r.i = U(jbytes("0", 1));
    else if (!strcmp(name, "loadAsset")) r.i = U(load_asset((int32_t)a[0].i, (int32_t)a[1].i));
    else if (!strcmp(name, "GetFileCode")) r.i = (uint64_t)(int64_t)resource_mask();
    else if (!strcmp(name, "GetResourceDLCount") || !strcmp(name, "GetResourceLDCountMax") ||
             !strcmp(name, "GetFileCheckCount") || !strcmp(name, "GetFileCheckMax")) r.i = 0;
    else if (!strcmp(name, "loadTexture")) r.i = U(load_texture(J(a[0].i)));
    else if (!strcmp(name, "loadRawResourceBuffer")) {
        static const char *raw[] = {"person.anmb2", "r_chocobo.png", "moogle.png"};
        int i = (int)a[0].i;
        if (i >= 0 && i < 3) { char p[1100]; snprintf(p, sizeof p, "%s/%s", g_res_dir, raw[i]); r.i = U(bytes_of_file(p)); }
    } else if (!strcmp(name, "getFontHeight")) r.i = (uint64_t)(int64_t)font_height((float)a[0].d);
    else if (!strcmp(name, "drawFont")) {  /* drawFont(String ch, int cell, float textSize, int yOff) */
        jobj *s = J(a[0].i);
        int cell = (int)a[1].i, h = font_height((float)a[2].d);
        if (cell > 0 && h > cell) h = cell;
        if (h < 1) h = 1;
        jobj *o = jints(h * h + 2);
        font_draw_game(s && s->str ? s->str : "", s ? s->len : 0, (float)a[2].d, cell, (int32_t *)o->data, h * h + 2);
        r.i = U(o);
    } else if (!strcmp(name, "IsResourceDLSuccess")) r.i = 1;
    else if (!strncmp(name, "IsResourceDL", 12) || !strcmp(name, "IsFileCheckExec") || !strcmp(name, "isCloudActive") ||
             !strcmp(name, "isConnecting") || !strcmp(name, "isConnectSuccess"))
        r.i = 0;
    else if (!strcmp(name, "isEditTextExec")) r.i = (uint64_t)g_edit_exec;
    else if (!strcmp(name, "playSound") || !strcmp(name, "stopSound") ||
             !strcmp(name, "startCloud") || !strcmp(name, "setupLevelTbl") || !strcmp(name, "webTo") ||
             !strcmp(name, "http2data") || !strcmp(name, "http2data_c"))
        r.i = 0;
    else {
        static char seen[64][48];
        static int nseen;
        int known = 0;
        for (int i = 0; i < nseen; i++) if (!strcmp(seen[i], name)) known = 1;
        if (!known && nseen < 64) { snprintf(seen[nseen++], 48, "%s", name); rt_log("[java] %s%s: no host version yet (returns 0)\n", name, sig); }
    }
    return r;
}

/* ------------------------------------------------------------------ JNIEnv */

static uint64_t g_jni_table[240];
static uint64_t g_env_obj;     /* JNIEnv* points here; holds the table pointer */
static jobj *g_activity_class;

/* read the arguments of a static call according to the method signature */
static int read_args(const char *sig, gargs_t *g, const uint64_t *jvalues, jv *out) {
    int n = 0;
    for (const char *p = sig + 1; *p && *p != ')'; n++) {
        char t = *p;
        int is_fp = (t == 'F' || t == 'D');
        while (*p == '[') p++;
        if (*p == 'L') p = strchr(p, ';') + 1; else p++;
        if (t == '[') is_fp = 0;
        if (jvalues) {
            if (t == 'F') { float f; memcpy(&f, &jvalues[n], 4); out[n].d = f; }
            else if (t == 'D') memcpy(&out[n].d, &jvalues[n], 8);
            else out[n].i = jvalues[n];
        } else if (is_fp) out[n].d = gargs_double(g);  /* floats are promoted to double in varargs */
        else out[n].i = gargs_int(g);
    }
    return n;
}

static void set_ret(ctx_t *c, const char *sig, jv r) {
    char rt = strchr(sig, ')')[1];
    if (rt == 'F') RETF((float)r.d);
    else if (rt == 'D') RETD(r.d);
    else if (rt == 'Z' || rt == 'B') RET(r.i & 0xff);
    else if (rt == 'I') RET((uint32_t)r.i);
    else RET(r.i);
}

static void static_call(ctx_t *c, int mode) {  /* mode 0 varargs, 1 va_list, 2 jvalue array */
    jobj *m = J(A(2));
    if (!m || m->kind != J_METHOD) rt_fatal("CallStatic*Method with a bad method id");
    jv args[16];
    gargs_t g;
    if (mode == 0) gargs_regs(&g, c, 3, 0);
    else if (mode == 1) gargs_va(&g, c, A(3));
    read_args(m->sig, &g, mode == 2 ? (const uint64_t *)P(3) : NULL, args);
    jv r = java_call(m->str, m->sig, args, 16);
    set_ret(c, m->sig, r);
}
static void jni_call_static(ctx_t *c) { static_call(c, 0); }
static void jni_call_static_v(ctx_t *c) { static_call(c, 1); }
static void jni_call_static_a(ctx_t *c) { static_call(c, 2); }

static void jni_find_class(ctx_t *c) {
    if (!strcmp(S(1), "com/square_enix/android_googleplay/ffl_gp/MainActivity")) { RET(g_activity_class); return; }
    jobj *o = jnew(J_CLASS);
    o->str = strdup(S(1));
    RET(o);
}
static void jni_get_static_method_id(ctx_t *c) {  /* one id per method, as real JNI (a new object per call grew the method list, review 3.1) */
    static jobj *ids[256];
    static int nids;
    pthread_mutex_lock(&g_jlock);
    for (int i = 0; i < nids; i++)
        if (!strcmp(ids[i]->str, S(2)) && !strcmp(ids[i]->sig, S(3))) { jobj *m = ids[i]; pthread_mutex_unlock(&g_jlock); RET(m); return; }
    pthread_mutex_unlock(&g_jlock);
    jobj *m = jnew(J_METHOD);
    m->str = strdup(S(2));
    m->sig = strdup(S(3));
    pthread_mutex_lock(&g_jlock);
    if (nids < 256) ids[nids++] = m;
    pthread_mutex_unlock(&g_jlock);
    RET(m);
}
static void jni_zero(ctx_t *c) { RET(0); }
static void jni_identity(ctx_t *c) { RET(A(1)); }
static void jni_new_local_ref(ctx_t *c) {  /* a fresh local ref: the object lives for another JNI_KEEP_FRAMES */
    pthread_mutex_lock(&g_jlock);
    if (A(1) && !J(A(1))->global) J(A(1))->born = g_jframe;
    pthread_mutex_unlock(&g_jlock);
    RET(A(1));
}
static void jni_new_global_ref(ctx_t *c) {
    pthread_mutex_lock(&g_jlock);
    if (A(1)) J(A(1))->global++;
    pthread_mutex_unlock(&g_jlock);
    RET(A(1));
}
static void jni_delete_global_ref(ctx_t *c) {
    pthread_mutex_lock(&g_jlock);
    if (A(1) && J(A(1))->global > 0 && --J(A(1))->global == 0) J(A(1))->born = g_jframe;  /* a local again: freed after the delay */
    pthread_mutex_unlock(&g_jlock);
}
static void jni_void(ctx_t *c) { (void)c; }
static void jni_new_string_utf(ctx_t *c) { RET(jstring(S(1))); }
static void jni_string_utf_len(ctx_t *c) { RET(J(A(1))->len); }
static void jni_string_utf_chars(ctx_t *c) { if (A(2)) ST8(A(2), 0); RET(J(A(1))->str); }
static void jni_array_len(ctx_t *c) { RET(A(1) ? J(A(1))->len : 0); }
static void jni_array_elems(ctx_t *c) { if (A(2)) ST8(A(2), 0); RET(A(1) ? J(A(1))->data : NULL); }
static void jni_new_byte_array(ctx_t *c) { RET(jbytes(NULL, (int)A(1))); }
static void jni_new_int_array(ctx_t *c) { RET(jints((int)A(1))); }
static void jni_get_byte_region(ctx_t *c) { memcpy(P(4), J(A(1))->data + A(2), A(3)); }
static void jni_set_byte_region(ctx_t *c) { memcpy(J(A(1))->data + A(2), P(4), A(3)); }
static void jni_get_int_region(ctx_t *c) { memcpy(P(4), J(A(1))->data + 4 * A(2), 4 * A(3)); }
static void jni_set_int_region(ctx_t *c) { memcpy(J(A(1))->data + 4 * A(2), P(4), 4 * A(3)); }

static int g_unimpl_slot[240];
static void jni_unimpl(ctx_t *c) { (void)c; rt_fatal("JNI function not implemented (see the [jni] slot log)"); }

void jni_set_language(int lang) {
    if (getenv("FFD_LANG")) return;  /* the environment wins (tests) */
    g_language = lang;
    font_language = lang;
}

void jni_init(void) {
    /* FFD_LANG: getLanguage value (0 ja, 1 en, 2 fr, 6 zh-Hans, 7 zh-Hant, 8 ko; TEXT.md) */
    if (getenv("FFD_LANG")) g_language = atoi(getenv("FFD_LANG"));
    font_language = g_language;
    rt_log("language %d (getLanguage)\n", g_language);
    g_activity_class = jnew(J_CLASS);
    g_activity_class->global = 1;  /* the host's own */
    g_activity_class->str = strdup("com/square_enix/android_googleplay/ffl_gp/MainActivity");
    uint64_t un = THUNK(jni_unimpl);
    for (int i = 0; i < 240; i++) { g_jni_table[i] = un; g_unimpl_slot[i] = 1; }
#define SLOT(i, f) (g_jni_table[i] = THUNK(f), g_unimpl_slot[i] = 0)
    SLOT(4, jni_zero);                  /* GetVersion */
    SLOT(6, jni_find_class);
    SLOT(15, jni_zero);                 /* ExceptionOccurred */
    SLOT(16, jni_void);                 /* ExceptionDescribe */
    SLOT(17, jni_void);                 /* ExceptionClear */
    SLOT(21, jni_new_global_ref);       /* NewGlobalRef */
    SLOT(22, jni_delete_global_ref);    /* DeleteGlobalRef */
    SLOT(23, jni_void);                 /* DeleteLocalRef */
    SLOT(25, jni_new_local_ref);        /* NewLocalRef */
    SLOT(26, jni_zero);                 /* EnsureLocalCapacity */
    SLOT(31, jni_identity);             /* GetObjectClass (only MainActivity is ever asked) */
    SLOT(113, jni_get_static_method_id);
    for (int t = 0; t < 10; t++) {      /* CallStatic<Type>Method, ...V, ...A */
        SLOT(114 + 3 * t, jni_call_static);
        SLOT(115 + 3 * t, jni_call_static_v);
        SLOT(116 + 3 * t, jni_call_static_a);
    }
    SLOT(167, jni_new_string_utf);
    SLOT(168, jni_string_utf_len);
    SLOT(169, jni_string_utf_chars);
    SLOT(170, jni_void);                /* ReleaseStringUTFChars */
    SLOT(171, jni_array_len);
    SLOT(176, jni_new_byte_array);
    SLOT(179, jni_new_int_array);
    SLOT(184, jni_array_elems);         /* GetByteArrayElements */
    SLOT(187, jni_array_elems);         /* GetIntArrayElements */
    SLOT(192, jni_void);                /* ReleaseByteArrayElements */
    SLOT(195, jni_void);                /* ReleaseIntArrayElements */
    SLOT(200, jni_get_byte_region);
    SLOT(203, jni_get_int_region);
    SLOT(208, jni_set_byte_region);
    SLOT(211, jni_set_int_region);
    SLOT(222, jni_array_elems);         /* GetPrimitiveArrayCritical */
    SLOT(223, jni_void);                /* ReleasePrimitiveArrayCritical */
    SLOT(228, jni_zero);                /* ExceptionCheck */
    g_env_obj = (uint64_t)(uintptr_t)g_jni_table;
}

uint64_t jni_env(void) { return (uint64_t)(uintptr_t)&g_env_obj; }
uint64_t jni_activity(void) { return (uint64_t)(uintptr_t)g_activity_class; }
