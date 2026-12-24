/* Can this slot of save.bin be played? Its checksum only says that nothing changed it by accident. Pure bytes: tools/win/savecheck-test.c. Layout: SAVES.md on
 * the decomp branch.
 *   SAVE_LENIENT  a save that is already here: only what is certain to end the game (a party without a hero, a party, hero or chapter that does not exist)
 *   SAVE_STRICT   a file from outside (Import): also the other fields the game takes as a place in a table, and the names */
#pragma once
#include <stddef.h>
#include <stdint.h>

#define SAVE_FILE_SIZE 260000
#define SAVE_SLOTS 16            /* the last one = the Quick Save */
enum { SAVE_LENIENT, SAVE_STRICT };

const uint8_t *save_slot(const uint8_t *file, int n);               /* its first byte */
int save_slot_whole(const uint8_t *slot);                           /* used, and the checksum is right */
const char *save_slot_wrong(const uint8_t *slot, int how);          /* what is wrong, for the log; NULL = it can be played */
/* a whole file from outside: 1 = fine. At least one whole slot, and none of the whole ones wrong (SAVE_STRICT). why may be NULL */
int save_file_ok(const uint8_t *file, size_t n, const char **why);
