/* Test-only environment hooks (Fable review 6.3). A hook that injects a fault (exit mid-move, a kill before a save rename, a stall), forces
 * a test state (JNI poison, a test battle background, field pokes) or switches off part of the game for a debug comparison is read with
 * test_getenv(). Builds with the CMake option FFD_TEST_HOOKS=OFF (every release package: tools/linux/package.sh, tools/win/package.sh,
 * make dist, the Android release type) compile them out: the variable is ignored and stderr says so. Dev builds default to ON (route
 * gates, leak runs, rccheck steps that use them). Not here on purpose: FFD_TEST_MOVE_TO, FFD_IMPORT_DIR and FFD_PICK_FOLDER stand in for
 * the folder pickers, do nothing a player cannot do with the picker, and the release checklist (rccheck) needs them on the packages. */
#ifndef FFD_TESTHOOKS_H
#define FFD_TESTHOOKS_H
#include <stdio.h>
#include <stdlib.h>
#include "ffd_testhooks.h"

static inline const char *test_getenv(const char *name) {
    const char *v = getenv(name);
#if FFD_TEST_HOOKS
    return v;
#else
    if (v) fprintf(stderr, "%s ignored: this build has no test hooks (FFD_TEST_HOOKS=OFF)\n", name);
    return NULL;
#endif
}
#endif
