/* The game closes and opens again by itself (Dimensional Rifts: "Open the rift", "Leave the rift"). A new start, not a reload: it decides what it plays
 * as every start does (datadir_run_*) and shares nothing with this one. The order for a caller: write what the next start plays; when that worked,
 * reopen_request().
 * Shared by all: reopen.c. Each platform has its own file:
 *   reopen_linux.c  the process replaces itself: Steam and RecompLauncher keep the game.
 *   reopen_win.c    the first process stays, without window or files, until the last one has ended: a launcher that waits for it keeps the game.
 *   reopen_mac.c    the process replaces itself: one Dock icon, the app stays in front. With what reopen.c does.
 *   reopen_android.c  a black page in a process of its own (ReopenActivity) ends this process and starts the game. With what reopen.c does.
 * reopen.c is the shared part of Windows and Linux. */
#pragma once
#include <stddef.h>
struct SDL_Window;

/* for the pages */
int reopen_possible(void);    /* 1 = it can; asked before a page offers it */
void reopen_request(void);    /* open again after the end of this process, and quit now (the host's quit) */
/* for the hosts of both versions */
void reopen_host(struct SDL_Window *win, void (*quit)(void));  /* once the window is there */
void reopen_window(struct SDL_Window *win);  /* winopts_init: before the window is shown and before fullscreen: its size, place and display as they were */
void reopen_frame(struct SDL_Window *win);   /* each frame, test builds only: FFD_TEST_REOPEN=MS:COUNT opens it again by itself, COUNT times */
int reopen_again(void);       /* 1 = this start is such a reopening */
/* for main, the outermost one only (what the 1.1.3 library asked for gets there too) */
int reopen_begin(int argc, char **argv);  /* first: keeps the arguments and the environment as they came. -1 = go on, else the exit code */
int reopen_now(int rc);       /* last, after SDL_Quit: returns rc when nobody asked, else opens the game again */
/* for the platform files */
const char *reopen_failed(int ask);  /* the sentence when it could not be opened again; ask: FFD_REOPEN_ASK's number (2 = a run plays next) */
int reopen_env(const char *key, char *out, size_t n);  /* 1 = set. FFD_REOPEN_ASK: asked; FFD_REOPEN_WIN: the window's place, to hand on */
char *reopen_test_args(int k);  /* tests: FFD_TEST_REOPEN_ARGS="for the first reopening || for the second ..": other arguments (a script would run again and
                                 * again otherwise). NULL = the same as before */
