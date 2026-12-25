/* The ways a picture leaves the program ("Your run"): the clipboard and its folder on a computer, the share window on Android. "Save as..." is import.c's
 * run_file_io with a name that ends in .png. No network anywhere. */
#pragma once
#include <stddef.h>
#include <stdint.h>

enum { SO_COPY = 1, SO_FOLDER = 2, SO_SHARE = 4 };
int so_ways(void);                                                     /* which of them this system has (SO_*) */
int so_copy_picture(const uint8_t *png, size_t n, const uint8_t *rgba, int w, int h);  /* 0 = it is in the clipboard */
int so_show_file(const char *path);                                    /* its folder in the system's file manager; 0 ok */
int so_share_picture(const char *path);                                /* Android's share window with this PNG; 0 = it opens */
int so_file_url(const char *path, char *out, size_t n);                /* "/a b" -> "file:///a%20b", "C:\\a" -> "file:///C:/a" (there letters beyond ASCII stay as they are); 0 ok, -1 = too long or not a whole path */
