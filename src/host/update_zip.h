/* The update's Windows package, unpacked from memory into a new folder (update_win.c). Test: tools/win/updwin-test.py */
#pragma once
#include "atom.h"
#include "update.h"
#ifdef _WIN32
#include <wchar.h>
enum { UPDATE_ZIP_FILES = 200, UPDATE_ZIP_BYTES = 400000000 };
/* `dir` is made here (it must not be there yet) and holds what lies in the zip's one folder: ffd.exe, a few texts and ffd-VERSION/. dir\list.txt names every
 * file, before the first is written. Every checksum is looked at, every file is on the disk when this returns. *done runs up to len. On a failure the caller
 * takes away what the list names */
update_why_t update_zip_unpack(const uint8_t *zip, size_t len, const char *version, const wchar_t *dir, const atom_int *stop, atom_i64 *done);
#endif
