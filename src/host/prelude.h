/* The Prelude under the settings menu (owner 12-19, B SETTINGS-B.md section 1): opening the menu fades the game's music out (then the
 * game pauses, as before) and plays the Prelude from the player's own main.obb; closing fades it out and the game's music back in. At the
 * title the game's own Prelude plays on (no restart): the game is not paused and its sound keeps updating. Muted / volume 0: as before. */
#pragma once
#include <SDL3/SDL.h>
typedef struct {
    const char *obb;                 /* the playing version's main.obb */
    SDL_AudioStream **game;          /* the game's own stream (its gain ramps); may point at NULL */
    float (*volume)(void);           /* the master volume now, 0..1 */
    int (*bgm)(void);                /* the game's current BGM id (1 = the Prelude, at the title) */
    int (*chiptune)(void);           /* the game's chiptune setting: sndc0_1.dat */
    void (*sound_update)(void);      /* SoundCtrlClass::Update, each menu frame at the title and on the map */
} prelude_host_t;
void prelude_init(const prelude_host_t *h, int mute);
enum { PRELUDE_MAP = 2 };
/* every loop pass, before the pause decision. menu: 0 = closed, 1 = the settings, PRELUDE_MAP = the map page, under which the place's own music plays on.
 * Returns 1 when the menu wants the game paused now (0 while the game's music fades out, at the title, and on the map) */
int prelude_menu_frame(int menu, int want_pause);
void prelude_volume(void);  /* the master volume changed */
int prelude_playing(void);
