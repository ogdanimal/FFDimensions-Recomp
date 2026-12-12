#pragma once
#include "runtime.h"

typedef struct { const char *name; guest_fn fn; } import_def_t;
extern const import_def_t imports_libc[], imports_gl[], imports_sl[];
uint64_t fake_sF(void);
uint64_t sl_data_symbol(const char *name);
void set_data_root(const char *p);
