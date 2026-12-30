/* The Linux package (tar.gz), from memory into a new folder. Everything in the archive must lie in one folder `top`; that one is left out: its files come
 * straight into `dir`. Plain files and folders only: a link, a device, a second file of the same name, a name update_name_ok refuses or a wrong
 * sum = UPDATE_WRONG_FILE. `dir` must not exist yet; when it fails, everything it made is gone again, and nothing else. *done: from 0 to len */
#pragma once
#include "atom.h"
#include "update.h"
enum { UPDATE_TAR_FILES = 500 };                 /* never more entries than this */
#define UPDATE_TAR_BYTES ((int64_t)600 << 20)    /* nor more bytes: today's package has 56 MB. Unpacked in memory first */
update_why_t update_tar_unpack(const uint8_t *gz, size_t len, const char *top, const char *dir, const atom_int *stop, atom_i64 *done);
