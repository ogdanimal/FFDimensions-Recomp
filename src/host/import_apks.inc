/* One-file import (issue #11): an .apks file, the export a backup app (SAI and others) makes of the installed game: a zip with the game's split
 * APKs in it. Included by import.c. The parts are unpacked into <data folder>/import-apks-tmp and imported from there by import_from, with every
 * check it does on a folder. Nothing inside the file is trusted: a part is known by its SHA-256, or (0.9.2, another packing of a 1.2.0 file)
 * by the parts it holds, which import120 then checks by their own SHA-256; never by its name or size alone; no name from the file
 * ever becomes a path; entries, sizes and their number have limits; a part's name only serves to say which one is wrong or damaged.
 * Version 1.1.3 (one APK and its data file) works the same way if an export holds both. */
#define APKS_MAX_PARTS 32                    /* APKs looked at in one file (an export of the game has five) */
#define APKS_MAX_PART (400u << 20)           /* bytes, one part unpacked (the largest real one: 200 MB) */
#define APKS_MAX_TOTAL ((uint64_t)1 << 30)   /* bytes, all parts */

static int ends_ci(const char *s, const char *ext) { size_t a = strlen(s), b = strlen(ext); return a > b && !SDL_strcasecmp(s + a - b, ext); }
static const char *base_name(const char *p) { const char *b = p; for (; *p; p++) if (*p == '/' || *p == '\\') b = p + 1; return b; }

/* 0.9.2: a backup of the game is known by what is in it, whatever its ending: .apks (SAI and others), .xapk (parts named by package, a
 * manifest.json), .apkm when it is a plain zip, or a .zip someone made of the files. ".apks file" stays the word on the pages. */
static int backup_name(const char *n) { return ends_ci(n, ".apks") || ends_ci(n, ".xapk") || ends_ci(n, ".apkm") || ends_ci(n, ".zip"); }
static const char *backup_word(const char *file) { return ends_ci(file, ".apks") || ends_ci(file, ".apks file") ? ".apks file" : "backup file"; }

static void apks_clean(const char *st) {  /* only our own names, then the folder if it is empty */
    char f[2200];
    for (int i = 0; i < N_ARR(IMPORT_SPLITS); i++) { snprintf(f, sizeof f, "%s/%s", st, IMPORT_SPLITS[i].name); remove(f); }
    for (int i = 0; i < N_ARR(IMPORT_V113); i++) { snprintf(f, sizeof f, "%s/%s", st, IMPORT_V113[i].name); remove(f); }
    snprintf(f, sizeof f, "%s/part.tmp", st); remove(f);
    rmdir(st);
}
static int apks_part(const zent_t *t) {  /* an entry worth unpacking: any APK, or a file of the size of 1.1.3's data file */
    if (ends_ci(t->name, ".apk")) return 1;
#ifdef FFD_WITH_V113
    return ends_ci(t->name, ".obb") && v113_size((long long)t->usize);
#else
    return 0;
#endif
}
static void str_swap(char *s, size_t n, const char *from, const char *to) {  /* every `from` in s becomes `to` */
    char out[4096];
    size_t o = 0, fl = strlen(from);
    for (const char *p = s; *p && o + 1 < sizeof out; ) {
        if (fl && !strncmp(p, from, fl)) { o += (size_t)snprintf(out + o, sizeof out - o, "%s", to); if (o >= sizeof out) o = sizeof out - 1; p += fl; }
        else out[o++] = *p++;
    }
    out[o] = 0;
    snprintf(s, n, "%s", out);
}
static const char *apks_split_name(const char *entry) {  /* the needed split this entry is called like, or NULL */
    for (int i = 0; i < N_ARR(IMPORT_SPLITS); i++) if (split_req(i) && !strcmp(base_name(entry), IMPORT_SPLITS[i].name)) return IMPORT_SPLITS[i].name;
    return NULL;
}
static int apks_unpack(zip_t *z, const char *st, const char *file, char *err, size_t en) {  /* 0 ok, 1 problem, 2 user quit */
    char part[2100], tmp[2110], dest[2200], got[65], e[600], broken[300] = "";
    int np = 0;
    uint64_t total = 0;
    for (int i = 0; i < z->n; i++) if (apks_part(&z->e[i])) { np++; total += z->e[i].usize; }
    if (!np) { snprintf(err, en, "There are no game files in %s.\n\n" NEED, file); return 1; }
    if (np > APKS_MAX_PARTS || total > APKS_MAX_TOTAL) { snprintf(err, en, "%s is not an export of this game: it is too large.\n\n" NEED, file); return 1; }
    g_total[0] += 2 * total;
    snprintf(part, sizeof part, "%s/part", st);
    snprintf(tmp, sizeof tmp, "%s.tmp", part);
    for (int i = 0; i < z->n; i++) {
        const zent_t *t = &z->e[i];
        if (!apks_part(t)) continue;
        const char *want = apks_split_name(t->name), *as = NULL;
        e[0] = 0;
        int r = zip_extract(z, i, part, e, sizeof e);
        if (r == -2) return 2;
        if (r == -3) { snprintf(err, en, "%s", e); return 1; }  /* this computer's disk, not the file */
        if (r) {
            fprintf(stderr, "import: %s: %s\n", file, e);
            if (want) snprintf(broken + strlen(broken), sizeof broken - strlen(broken), "%s%s", broken[0] ? ", " : "", want);
            continue;
        }
        r = sha_file(tmp, got);
        if (r == -2) { remove(tmp); return 2; }
        if (r) { remove(tmp); snprintf(err, en, "Cannot read %s", tmp); return 1; }
        for (int k = 0; k < N_ARR(IMPORT_SPLITS) && !as; k++) if (!strcmp(got, IMPORT_SPLITS[k].sha)) as = IMPORT_SPLITS[k].name;
        for (int k = 0; k < N_ARR(IMPORT_V113) && !as; k++) if (!strcmp(got, IMPORT_V113[k].sha)) as = IMPORT_V113[k].name;
        int right = as != NULL;
        if (!as) {  /* issue 26: another packing of one of the 1.2.0 files, whatever the entry is called: known by what it holds */
            int exact = 0;
            const int ck = contents_kind_file(tmp, &exact);
            if (ck >= 0 && (exact || !want)) { as = IMPORT_SPLITS[ck].name; right = exact; }
        }
        if (!as) as = want;  /* not the right file: import120 says so by its name */
        if (!as && !strcmp(base_name(t->name), "split_config.xhdpi.apk")) as = "split_config.xhdpi.apk";  /* another packing of the icon's split: kept for
                                                                                                            * import_icon, which goes by the picture's own hash */
        snprintf(dest, sizeof dest, "%s/%s", st, as ? as : "");
        if (!as || (!right && file_exists(dest))) { remove(tmp); continue; }
        remove(dest);
        if (rename(tmp, dest) != 0) { remove(tmp); snprintf(err, en, "Cannot write %s (%s)", dest, strerror(errno)); return 1; }
    }
    for (int i = 0; broken[0] && i < N_ARR(IMPORT_SPLITS); i++) {  /* a damaged part counts unless a good one was there too */
        snprintf(dest, sizeof dest, "%s/%s", st, IMPORT_SPLITS[i].name);
        if (!split_req(i) || !strstr(broken, IMPORT_SPLITS[i].name) || file_exists(dest)) continue;
        snprintf(err, en, "The %s is damaged: %s cannot be unpacked. Export the game again with your backup app.\n\nFile: %s", backup_word(file), broken, file);
        return 1;
    }
    return 0;
}
static int import_apks(const char *file, char *err, size_t en) {  /* 0 ok, 1 problem (err filled), 2 user quit */
    char st[1200];
    zip_t z;
    FILE *f = fopen(file, "rb");
    if (!f) { snprintf(err, en, "Cannot read %s (%s)", file, strerror(errno)); return 1; }
    fclose(f);
    if (zip_open(&z, file)) { snprintf(err, en, "The %s is damaged or not complete. Export the game again with your backup app.\n\nFile: %s", backup_word(file), file); return 1; }
    z.cap = APKS_MAX_PART;
    snprintf(st, sizeof st, "%s/import-apks-tmp", datadir_root());
    if (!datadir_is_link(st)) { apks_clean(st); mkdir(st, 0755); }
    struct stat ss;
    if (datadir_is_link(st) || stat(st, &ss) != 0 || !S_ISDIR(ss.st_mode)) { zip_close(&z); snprintf(err, en, "Cannot write %s", st); return 1; }
    g_ph = 0;
    g_phase = "opening the .apks file";  /* (the page's words for every backup file) */
    if (!g_rl && !g_pw && !FR_ACTIVE) g_pw = SDL_CreateWindow("Importing game files...", 480, 72, 0);  /* as import120 */
    ui_pump(0, 1);
    int r = apks_unpack(&z, st, file, err, en);
    zip_close(&z);
    if (!r) {
        r = import_from(st, err, en);
        if (r == 1) {
            char in[1300], as[2100];
            snprintf(in, sizeof in, "in %s\n", st); snprintf(as, sizeof as, "in %s\n", file);
            str_swap(err, en, in, as);
        }
    }
    apks_clean(st);
    return r;
}

/* One file, whatever its ending (0.9.2): the whole game merged into one APK, or a backup of the game. A file that does not begin as a zip
 * is refused with a word on what to choose; one of the three files chosen alone is told so. */
static int import_file(const char *path, char *err, size_t en) {
    if (!begins_zip(path)) {
        if (ends_ci(path, ".apks")) return import_apks(path, err, en);  /* (its own words: damaged or not complete) */
        if (ends_ci(path, ".apkm")) snprintf(err, en, "This file cannot be imported: %s\n\nIt is not a zip file. An .apkm file of the older kind is locked: make a backup of the game on your phone instead (an .apks file).\n\n" NEED, base_name(path));
        else snprintf(err, en, "This file cannot be imported: %s\n\nChoose an .apks file (or .xapk, .apkm, .zip), or the folder with your game files.\n\n" NEED, base_name(path));
        return 1;
    }
    int skip120 = 0;
#ifdef FFD_WITH_V113
    skip120 = g_skip & 1 << FFD_V120;
#endif
    zip_t z;
    int mask = 0;
    if (zip_open(&z, path) == 0) { mask = contents_kinds(&z); zip_close(&z); }
    if (mask == 7 && !skip120) {  /* a merged APK: code, library and data in one file */
        const int r = import120_file(path, err, en);
        if (r == 0) g_imported = 1 << FFD_V120;
        if (r >= 0) return r;
    }
    if (mask) {
        snprintf(err, en, "This file cannot be imported alone: %s\n\nIt is one of the game's three files. Choose the folder that holds all three.\n\n" NEED, base_name(path));
        return 1;
    }
    return import_apks(path, err, en);
}

static int zip_speaks(const char *path) {  /* a .zip whose refusal says something about the game: it holds an APK. Any other one just lies there */
    zip_t z;
    int apk = 0;
    if (!ends_ci(path, ".zip")) return 1;
    if (zip_open(&z, path)) return 0;
    for (int i = 0; i < z.n && !apk; i++) apk = apks_part(&z.e[i]);
    zip_close(&z);
    return apk;
}
/* what the player chose: a folder (as before; a backup file directly in it counts too) or one file */
static int import_path(const char *path, char *err, size_t en) {
    struct stat st;
    g_v7a_seen = 0;
    if (stat(path, &st) == 0 && S_ISREG(st.st_mode)) return import_file(path, err, en);
    int r = import_from(path, err, en);
    if (r == 2 || (r == 0 && (g_imported & 1 << FFD_V120))) return r;
#ifdef FFD_WITH_V113
    if (g_skip & 1 << FFD_V120) return r;
#endif
    char name[4][512];
    int n = 0;
    for (int pass = 0; pass < 2 && n < 4; pass++) {  /* the first four backup files by name: .apks, .xapk and .apkm before any .zip */
        const int from = n;
        DIR *d = opendir(path);
        for (struct dirent *e; d && (e = readdir(d)); ) {
            if (e->d_name[0] == '.' || !backup_name(e->d_name) || (pass == 1) != (ends_ci(e->d_name, ".zip") != 0) || strlen(e->d_name) >= sizeof name[0]) continue;
            int k = n < 4 ? n++ : strcmp(e->d_name, name[3]) < 0 ? 3 : -1;
            if (k < from) continue;
            for (; k > from && strcmp(e->d_name, name[k - 1]) < 0; k--) memcpy(name[k], name[k - 1], sizeof name[0]);
            snprintf(name[k], sizeof name[0], "%s", e->d_name);
        }
        if (d) closedir(d);
    }
    const int had = r == 0 ? g_imported : 0;
    int said = 0;
    static char e1[4096];
    for (int i = 0; i < n; i++) {
        char f[2700];
        snprintf(f, sizeof f, "%s/%s", path, name[i]);
        g_done[0] = g_done[1] = g_total[0] = g_total[1] = 0;
        int a = import_apks(f, e1, sizeof e1);
        if (a == 2) return 2;
        if (a == 0) { g_imported |= had; return 0; }
        fprintf(stderr, "import: %s:\n%s\n", name[i], e1);
        if (r && !said && zip_speaks(f)) said = 1, snprintf(err, en, "%s", e1);  /* (it says more than "no game files") */
    }
    if (had) g_imported = had;
    return r;
}
