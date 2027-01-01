/* What every host does with the game library: the Java side's start-up order and per-frame calls. */
#pragma once
#include <stdint.h>

/* Load libjniproxy.so, set up data paths (ffd-data/ in the current folder), run .init_array.
 * Returns 0 on success. */
/* Where saves live (default "ffd-data", relative to the current folder). Call before game_load(). */
void game_set_data_dir(const char *dir);
const char *game_data_dir(void);
int game_load(const char *lib, const char *obb, const char *raw_dir);
/* MainActivity.sizeChange(w, h): surface size in pixels. */
void game_size(int w, int h);
/* MainActivity.init(); returns its result (0 = ok). */
uint64_t game_init(void);
/* MainActivity.render(): one frame. */
void game_render(void);
int game_redraw(void);
int game_scene(void);
int game_se_level(void);       /* the game's Config: sound effects, 0..100 */
int game_bgm(void);            /* the game's current BGM id (1 = the Prelude) */
int game_chiptune(void);       /* the chiptune music setting */
void game_sound_update(void);  /* SoundCtrlClass::Update: refills the music stream (the Prelude at the title, menu open) */        /* GameClass scene: 3 field, 4 battle; -1 before init */
int game_battle_state(void);  /* 2 waiting for a command (a clean picture), 1 no message, 0 a message / not a battle */  /* on the field with nothing open (the language change's quiet moment) */
void game_lang_set_boot(int code);  /* the settings language code this run started with */
int game_title_state(void);         /* rewards.h TITLE_* */
void game_title_request(void);      /* back to the title screen, as the game's own Config row does it */
void game_lang_request(int code);   /* live: at the next quiet moment on the field (game.c) */
int game_lang_now(void);            /* the language in the game now; -2 = a change waits for a quiet moment */  /* the game's draw half only (MainScene::Paint), for the settings menu; 0 = not available yet */
/* MainActivity.touch(action, id, x, y): action 0 down, 1 move, 2 up; id = pointer 0/1;
 * x, y in surface pixels (top-left origin). */
void game_touch(int action, int id, float x, float y);
int game_touch_look(void);  /* what the game knows of finger 0: touchq.h TOUCHQ_NEW | TOUCHQ_HELD */
void game_touch_reset(void);  /* the game's resetTouch: every touch state cleared, no release (touchq.h touchq_cancel) */
/* Window focus lost / back: pause the game's sound (the host stops calling render meanwhile) / resume it. */
void game_suspend(void);
void game_resume(void);
/* The Android back key (desktop: Escape). The game sees it only while it has assigned the button. */
void game_back(void);

/* Keys (src/runtime/padui.c + keys.c; docs/NOTES.md "Gamepad UI"): name = up, down, left, right (walk on the
 * field, move the game's cursor or the focus frame elsewhere), a or confirm, b (cancel / field menu), x (secondary),
 * l, r (previous / next member), start, back (the Android back key). A host may handle more names (the window
 * host's virtual gamepad: pad-*) through game_key_host, which returns 1 if it took the name (down = -1: asking). */
void game_key(const char *name, int down);
int game_key_known(const char *name);
extern int (*game_key_host)(const char *name, int down);

/* Audio (docs/decomp/AUDIO.md): mix `frames` stereo frames at AUDIO_RATE (48 kHz, s16) from the
 * OpenSL players, append them to the --wav file if one is open; returns the samples (valid until the
 * next call). Call on the game thread, between render() calls. */
const int16_t *game_audio_pull(int frames);
/* Hosts without an audio device: pull as much audio as wall-clock time since the first call says,
 * so the game's queues drain at the real rate. */
void game_audio_by_clock(void);
/* Close the --wav file (fixes up its header). */
void game_audio_close(void);

/* Test script, shared by the hosts:
 *   --shot N:file.png   write the frame drawn by render() call N (0-based) to a PNG
 *   --tap N:x:y         touch down at frame N, up 4 frames later (> one 30 Hz logic tick)
 *   --drag N:x0:y0:x1:y1:len[:hold]  down at N, moves over len frames, up `hold` frames later (default 4);
 *                       a drag with a long hold walks on the field (slide pad)
 *   --autotap N0:P:x:y:END  a --tap every P frames from N0 to END (a frame, or a tag: stop once it fires);
 *                       pages story text
 *   --back N            back key at frame N
 *   --key N:name:len    hold key `name` (see game_key) from frame N for len frames
 *   --keys-until TAG    once TAG fires, drop key events timed from frames or from tags that fired before it (e.g. stop
 *                       a walk at scene4; keys timed from later tags such as BattleMenuMain+N still run)
 *   --goto N:x:y        walk to field tile (x, y) with the script d-pad (x first; the other axis when a step stalls;
 *                       paused in battles; ends on arrival, when both axes stall, or on a map change; tag `goto`)
 *   --field-mode N:mode TEST shortcut: FieldClass::SetNextMode(mode), e.g. 0x30007 = world map viewer
 *   --battle N:formation  TEST shortcut: start a battle with that formation id from the field (the four calls of STATE.md; works in the ref flavour)
 *   --map N:id[:x:y:dir[:scenario]]  TEST shortcut: SetMapChange to map `id` from the field; with a scenario: var5[3] = scenario, then SetMapChangeLoad (TRIGGERS B21.4)
 *   --flag N:type:index:value / --var N:type:index:value  TEST shortcut: FieldClass::SetFlag (one bit) / SetVariable from the field (works in the ref flavour)
 *   --name-entry N:member  TEST shortcut: the event's NAME_INPUT (SetMenuNameInput(60, 20, member, 0) + mode 0x30003)
 * Any N can be `tag+N`: N frames after a debug-hook tag first fires (map<id>, op<hh>, name; game.c); `tag#k+N` counts
 * from the k-th time it fires (scene3#2 = back on the field after the first battle, goto#3 = the third --goto done).
 *   --wav file.wav      write the mixed audio output to a WAV file
 *   --save save.bin     start from this save file (copied over ffd-data/files/save.bin first; the game rewrites
 *                       its own copy). Resume from a suspend save at 1280x720: --tap 700:640:400 --tap 820:1015:398
 *                       --tap 880:1015:398 (Resume, two taps) --tap 1000:1096:347 (Yes) --tap 1080:640:360 (Load complete)
 * game_script_option() returns 1 if it consumed argv[i] and argv[i+1]. */
int game_script_option(const char *opt, const char *val);
/* Before render() of frame f: send scripted touches, request a screenshot if one is due. */
void game_script_before(int f);
/* After render() and the host overlays, before gl1_gpu_end_frame: test overlays (--overlay-test). */
void game_script_after(void);
/* Last frame number the script needs (so a host can stop after it). */
int game_script_last_frame(void);
