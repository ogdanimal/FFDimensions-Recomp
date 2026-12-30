/* see update_fake.c (test builds only) */
#pragma once
#include "update.h"
enum { FAKE_YES, FAKE_NO, FAKE_LOOK, FAKE_START, FAKE_CANCEL, FAKE_QUIET, FAKE_FINISH };
int update_fake(void);
void update_fake_get(update_info_t *out);
void update_fake_do(int what);
