/* Android's "Choose files" of the pixel art pages (artflow.h; settings_ui.c is the host): see custom_android.c. Desktop builds: empty */
#pragma once
#include <stddef.h>
#ifdef __ANDROID__
int custom_android_pick(void);                          /* asks Folder or Zip, runs the system picker and copies the choice; 1 = under way */
int custom_android_picked(char *path, size_t n);        /* 0 = still at it, 1 = path is the copy, 2 = nothing chosen or not copied */
int custom_android_progress(const char **title, const char **phase, const char **note);  /* 0..100, for the progress page */
void custom_android_tidy(void);                         /* removes the copy; at start also what an import that was cut off left */
void android_save_name(const char *name);               /* right before SDL_ShowSaveFileDialog: the file name the next save screen proposes, once (SDL has
                                                         * none on Android). ASCII; "" or NULL = none. Without a call: ffd-save.bin, a text file ffd-log.txt */
#else
static inline void android_save_name(const char *name) { (void)name; }  /* (SDL's own default name does it) */
#endif
