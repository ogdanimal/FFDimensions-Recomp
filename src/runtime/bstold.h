/* What the flags of the loaded save prove about monsters met (for the bestiary's choice "Met + story"): a story fight or a monster box leaves a flag behind. Both engines */
#pragma once
#include <stddef.h>
#include <stdint.h>
typedef void (*bo_found)(void *u, int rec, int beaten);
int bo_read(int (*flag)(void *u, int type, int group, int id), bo_found found, void *u);  /* flag: mapnow_flag; found may come twice for a monster. How many flags were set */
