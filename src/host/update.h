/* Update from inside the game. The core: update.c, the same on all systems. It looks, loads and checks, on one thread of its own.
 * Each system has its own file for what lies in the program's folder: update_win.c, update_linux.c, update_mac.c, update_android.c.
 * The pages and the hosts call it from the main thread. Nothing blocks, except update_boot. */
#pragma once
#include "atom.h"
#include <stddef.h>
#include <stdint.h>

/* ---- for the pages ---- */
typedef enum {
    UPDATE_OFF,       /* the player said No, or this build never looks (see why) */
    UPDATE_ASK,       /* not answered yet: show the question. Nothing has gone online */
    UPDATE_IDLE,      /* Yes, nothing to say (also: looked, no internet) */
    UPDATE_LOOKING,
    UPDATE_NEWEST,    /* looked: this is the newest */
    UPDATE_FOUND,     /* version (and notes) are there; can says whether Update may be offered */
    UPDATE_LOADING,   /* done / size */
    UPDATE_CHECKING,  /* checksum, unpacking, the new program's own check: Cancel still works */
    UPDATE_READY,     /* all done but the swap: update_finish() saves, closes and opens */
    UPDATE_FAILED,    /* why; nothing has been changed */
    UPDATE_WENT_BACK  /* this start: the new version didn't live, the old one is back (why: FINE), or it was never put in (why: NOT_INSTALLED, NOT_SWAPPED, SECOND_GAME, SAVES ..). Once */
} update_state_t;
typedef enum {
    UPDATE_FINE,
    /* why there is no Update button, only the release page */
    UPDATE_NO_RIGHTS, UPDATE_NO_SIGNATURE, UPDATE_HIDDEN_COPY /* macOS */, UPDATE_SECOND_GAME, UPDATE_NO_ROOM, UPDATE_DRIVE /* the disk can't do the swap safely (exFAT, some network drives) */,
    /* why it never looks */
    UPDATE_LAUNCHER, UPDATE_OWN_BUILD, UPDATE_NO_NETWORK_LIBRARY,
    /* why it failed */
    UPDATE_OFFLINE, UPDATE_BUSY /* GitHub's limit, a 5xx */, UPDATE_BROKEN_OFF, UPDATE_WRONG_FILE /* signature or checksum */, UPDATE_DISK, UPDATE_REFUSED /* the system won't start it */,
    /* WENT_BACK on Android: its installer was not let, mostly the player's own Cancel. No failure: "The update was not installed. Nothing has changed." */
    UPDATE_NOT_INSTALLED,
    /* 12-30, after the review (at the end: the numbers above stay) */
    UPDATE_NOT_PASSED,     /* FAILED: the new version didn't pass its own check: a file missing, another version, more than two minutes. REFUSED is only: the system would not start it at all */
    UPDATE_ADDRESS,        /* FAILED: GitHub sent us to an address that is not on our list. "Later" never comes: the page */
    UPDATE_LEFTOVERS,      /* FOUND, can 0: something of an earlier update, or of somebody else's, lies where the new version would go */
    UPDATE_SAVES,          /* FAILED or WENT_BACK: the saves couldn't be copied, so nothing was installed (Android). need > 0: that much room is missing */
    UPDATE_UNSIGNED,       /* FOUND, can 0, quiet 1: newer, but without our valid signature, in a build that has a key. NO_SIGNATURE stays for builds without one */
    UPDATE_NOT_SWAPPED,    /* WENT_BACK: all was ready, but the last step was refused. Nothing has changed */
    UPDATE_OTHER_OWNER,    /* FOUND, can 0: the game's folder belongs to another user of this computer (Linux): only they can update it from inside the game */
    UPDATE_NO_WAY_BACK,    /* WENT_BACK, version = this very one, the new: it never came up, and going back was refused. The game IS the new version now */
    UPDATE_NOT_OURS        /* FOUND, can 0, quiet 1: there is a signature, but it isn't ours, or what it signs isn't this version. (UNSIGNED: nothing to check yet) */
} update_why_t;
typedef struct {
    update_state_t state;
    update_why_t why;
    int can;               /* FOUND: 1 = offer Update, 0 = only the page (why) */
    int yes;               /* the player's own answer: 1 = looks by itself. The state may say something else for a while ("Look now" after a No) */
    int quiet;             /* FOUND: skipped, put off, or failed before: no line on the title, only in the settings */
    char version[24];      /* "0.9.7", "" = none */
    const char *notes;     /* UTF-8, at most 4 KB, plain text, "" until the signature has fitted; stays valid until the next look */
    int64_t done, size;
    int64_t need;          /* NO_ROOM, SAVES: the bytes that are missing, 0 = not known */
    const char *left;      /* LEFTOVERS: what lies beside the game's folder, names without the way there: "FFDimensions.update, FFDimensions.update.txt"; "" = not known. Nothing of it is ours to delete */
} update_info_t;
void update_get(update_info_t *out);   /* once a frame, cheap: no file, no lock that waits */

void update_answer(int yes);           /* the question, and the row in the settings; yes looks at once */
void update_look(void);                /* "Look now", also after a No: this one time */
void update_start(void);               /* FOUND -> LOADING */
void update_cancel(void);              /* LOADING, CHECKING -> FOUND; leaves nothing behind */
void update_later(void);               /* the line comes again with the next day's look */
void update_skip(void);                /* never again for this version */
int  update_finish(void);              /* READY: the page has saved. Asks the host to quit; 0 = refused, state FAILED */
const char *update_page(void);         /* the release's page for the browser: an address of ours, put together here */

/* ---- for the hosts (both game versions) ---- */
int  update_boot(int argc, char **argv);  /* the outermost main, the very first, before SDL: finishes or undoes what was cut off, --update-check, the guard. -1 = go on, else the exit code */
int  update_main_end(int rc);             /* the outermost main, the very last, after SDL_Quit, before reopen_now: the swap when update_finish asked for it (then it does not come back), else a proper end */
void update_begin(void);                  /* the data folder is known, settings are read: starts the daily look if it may */
void update_alive(void);                  /* the title or any page of ours stands and the loop runs: this version lives. Also the pages before the title (no data folder, the import): with the disk unplugged a good version must not go back */
void update_closing(void);                /* the player or the system ends the game in the proper way: not a failure, also before the title */
void update_end(void);                    /* before SDL_Quit: stops the thread */

/* ---- each system provides (only the core calls these) ---- */
extern const char k_update_package[];     /* "FFDimensions-linux-x64-v%s.tar.gz" */
update_why_t update_sys_can(int64_t package_size);         /* rights, room (about three times the size), a second game. No trace left. May touch the disk: called on the thread */
/* whole, checked bytes -> the new version, ready beside the old one. *done goes from 0 to len. *stop: give up. Undoes itself when it fails. On the thread */
update_why_t update_sys_unpack(const uint8_t *file, size_t len, const char *version, const atom_int *stop, atom_i64 *done);
update_why_t update_sys_try(const atom_int *stop);     /* starts the new one with --update-check VERSION, two minutes at most: nothing has changed yet. Android: the package's own check */
void update_sys_drop(void);                                /* the unpacked one away again */
int  update_sys_swap(void);                                /* the last step, after SDL_Quit: swap, open, guard. 0 or more = the exit code for main (Windows: this process was the guard until now); -1 = this version stays: the core opens it again, and that start says NOT_SWAPPED; UPDATE_STAYS(why) = the same with a better reason (SECOND_GAME, SAVES ..). Android: hands over to the installer, before the end */
#define UPDATE_STAYS(why) (-100 - (int)(why))
void update_need(int64_t bytes);                           /* the core has this one: how much room is missing, said by a system just before it answers NO_ROOM or SAVES */
void update_left(const char *names);                       /* the core has this one, too: the names (info.left), just before LEFTOVERS */
int  update_sys_start(int argc, char **argv);              /* the very first: is this start the guard, the keeper ..? -1 = no, else the exit code. Keeps the arguments for the start of the other version */
int  update_sys_boot(char went_back[24]);                  /* what was left half done; early, no library of ours loaded yet. went_back: the version that did not live, when this start is the way back */
void update_sys_lives(void);                               /* it lives: the way back may go (Windows: with the next start) */
void update_sys_closing(void);                             /* a proper end of a version that has not lived yet: no failure, guarded again next time */
int  update_sys_check(void);                               /* what `--update-check VERSION` looks at: all its own files are there, the 1.1.3 library loads. 1 = fine */
enum { UPDATE_CHECK_GOOD = 77 };                           /* that start's exit code when it is VERSION and the check is fine; anything else = not (0 could be an old program that does not know the switch) */

/* ---- for the unpackers (tar.gz: update_tar.c, zip: W) ---- */
int update_name_ok(const char *name);     /* plain relative name, no "..", no drive, no link; every unpacker asks this for every entry */
