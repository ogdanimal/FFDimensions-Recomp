#!/usr/bin/env bash
# The update's states (src/host/update.c) in a made-up world: update-core-test.sh WORKFOLDER [CASE]. Needs a C compiler with pthread; no SDL, no network, no game.
# The real files: update.c, update_job.c, update_list.c, update_sig.c, update_ver.c, net_get.c. SRC=FOLDER: other sources than ours. SAN=address or thread: with that checker
set -euo pipefail
R=$(cd "$(dirname "$0")/../.." && pwd); S=${SRC:-$R/src}; W=${1:?update-core-test.sh WORKFOLDER [CASE]}
mkdir -p "$W/src/host" "$W/src/runtime" "$W/in/SDL3" "$W/data"; W=$(cd "$W" && pwd)
# a copy of the sources in which runtime.h (it needs the generated code of a build) and SDL.h are stand-ins
cp "$S"/host/*.h "$S"/host/{update,update_job,update_list,update_sig,update_ver,net_get}.c "$W/src/host/"; cp "$S"/runtime/*.h "$S/runtime/sha256.c" "$W/src/runtime/"; cp -r "$S/third_party" "$W/src/"
echo 'void rt_log(const char *f, ...);' > "$W/src/runtime/runtime.h"
echo '#define FFD_TEST_HOOKS 1' > "$W/in/ffd_testhooks.h"; printf '#define FFD_PACK_ON 0\n#define FFD_PACK_SIZE 0\n' > "$W/in/ffd_packsrc.h"
cat > "$W/in/SDL3/SDL.h" <<'H'
#pragma once
#define SDLCALL
typedef struct { int value; } SDL_AtomicInt;
typedef struct SDL_Thread SDL_Thread;
int SDL_GetAtomicInt(SDL_AtomicInt *a);
int SDL_SetAtomicInt(SDL_AtomicInt *a, int v);
int SDL_AddAtomicInt(SDL_AtomicInt *a, int v);
SDL_Thread *SDL_CreateThread(int (*f)(void *), const char *name, void *u);
void SDL_DetachThread(SDL_Thread *t);
void SDL_Delay(unsigned ms);
unsigned long SDL_GetTicks(void);
H
"${CC:-cc}" -std=gnu11 -g -O1 -Wall ${SAN:+-fsanitize=$SAN} -I"$W/in" -I"$W/src/runtime" -I"$W/src" -o "$W/update-core" "$R/tools/ci/update-core-test.c" "$W"/src/host/{update_job,update_list,update_sig,net_get}.c "$W/src/runtime/sha256.c" "$W"/src/third_party/monocypher/{monocypher,monocypher-ed25519}.c -lpthread
exec "$W/update-core" "$W/data" ${2:+"$2"}
