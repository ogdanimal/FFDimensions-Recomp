/* Android command-line build of the prototype (no SDL library, no app): font.c only needs SDL_LoadFile. */
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>

void *SDL_LoadFile(const char *file, size_t *datasize) {
    FILE *f = fopen(file, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *p = malloc((size_t)n + 1);
    if (p && fread(p, 1, (size_t)n, f) != (size_t)n) { free(p); p = NULL; }
    fclose(f);
    if (p) p[n] = 0;
    if (datasize) *datasize = p ? (size_t)n : 0;
    return p;
}
