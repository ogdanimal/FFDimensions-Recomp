/* TEST: the software float routines against their translation (floattest113.c) */
#ifndef FFD_FLOATTEST113_H
#define FFD_FLOATTEST113_H
#include "g32.h"
int floattest113_run(g32 *c);  /* FFD113_FLOAT_TEST=N: 0 = not asked for or passed */
void floatcount113_install(void);  /* FFD113_FLOAT_COUNT=1 */
void floatcount113_report(void);
#endif
