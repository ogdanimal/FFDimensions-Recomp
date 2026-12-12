/* Resolve the guest's imported symbols to host thunks (functions) or host data. */
#include "imports.h"

static void missing_import(ctx_t *c) { (void)c; rt_fatal("call to an import with no shim"); }

uint64_t import_resolve(const char *name, int is_object) {
    char base[128];
    size_t n = strcspn(name, "@");
    if (n >= sizeof base) n = sizeof base - 1;
    memcpy(base, name, n);
    base[n] = 0;
    if (is_object) {
        if (!strcmp(base, "__sF")) return fake_sF();
        uint64_t v = sl_data_symbol(base);
        if (v) return v;
        rt_log("no host data for %s\n", base);
        return 0;
    }
    const import_def_t *tabs[] = {imports_libc, imports_gl, imports_sl};
    for (int t = 0; t < 3; t++)
        for (const import_def_t *d = tabs[t]; d->name; d++)
            if (!strcmp(d->name, base)) return host_thunk(d->fn, d->name);
    rt_log("no shim for import %s\n", base);
    return host_thunk(missing_import, "missing_import");
}
