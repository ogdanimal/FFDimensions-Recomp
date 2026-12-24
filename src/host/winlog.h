/* The run's log file in the data folder (Windows: winlog.c; macOS and Android: poslog.c). On Linux these do nothing. */
#pragma once
#include <stddef.h>
void winlog_start(void);                                     /* first thing in main: stdout / stderr into the log pipe */
void winlog_dir(const char *root);                           /* the data folder is known: logs\last-run.txt (the previous run kept) */
int winlog_drain(int ms);                                    /* wait until everything printed so far is in the file */
void winlog_end(void **out);                                  /* the last line is in the file and the file is closed; out[2]: the streams this start was given, for
                                                              * another start to inherit (NULL = none) (reopen.c) */
int winlog_folder(char *out, size_t n, const char *root);    /* the logs folder for "Show log folder"; 0 = no log file here */
int winlog_open_folder(const char *root);                    /* opens it in Explorer / Finder; 1 = opened. Android: saves the logs as one file where the player
                                                              * chooses; 1 = saved, 2 = no place was chosen. 0 = it did not work */
