/* The first seconds of the last songs, decoded: a song that starts again from its beginning (the battle music, the fanfare after it) does not decode them again (oggahead.c, 1.2.0).
 * Any thread may call oggkeep_forget; the rest belongs to the game's thread. */
#pragma once
#include <stdint.h>

#define OGGKEEP_SONGS 4
#define OGGKEEP_FRAMES (6 * 44100)  /* a new song's queue: six chunks of a second, 1.06 MB in 16-bit stereo */

/* which song: where its file lies in the game's one archive and how long it is (one place = one file, for the whole run), the frame its Reads end at, bytes a frame.
 * If a player can ever put another song in a song's place, that song needs a key of its own, and a swap has to call oggkeep_forget. */
typedef struct { int32_t at, size, end, frame_bytes; } oggkeep_song;

/* has and get look at both: the beginnings and the area's song */
int oggkeep_has(const oggkeep_song *s, int32_t pos, int32_t frames);                /* all of these frames are kept */
int oggkeep_get(const oggkeep_song *s, int32_t pos, int32_t frames, uint8_t *out);  /* 1 = copied, all of them; 0 = nothing done */
void oggkeep_put(const oggkeep_song *s, int32_t pos, int32_t frames, const uint8_t *pcm);  /* a Read's sound: from the song's start on without a gap, else it is not kept */
/* The area's song: its last Reads on the field, 1.41 MB. The game hands its sound to the mixer five to seven seconds before it is heard. When a battle's song takes over, those
 * seconds are thrown away unheard, and after the battle the song goes on right there (bgmresume.h): the same seconds once more. Another song empties it; no call during a battle. */
#define OGGKEEP_LAST 8
void oggkeep_area(const oggkeep_song *s, int32_t pos, int32_t frames, const uint8_t *pcm);
void oggkeep_forget(void);  /* all memory back (Android: the app goes to the background) */
