/* The run's log file in the data folder (Windows only; winlog.c). Elsewhere these do nothing. */
#pragma once
#include <stddef.h>
void winlog_start(void);                                     /* first thing in main: stdout / stderr into the log pipe */
void winlog_dir(const char *root);                           /* the data folder is known: logs\last-run.txt (the previous run kept) */
int winlog_drain(int ms);                                    /* wait until everything printed so far is in the file */
int winlog_folder(char *out, size_t n, const char *root);    /* the logs folder for "Show log folder"; 0 = no log file here */
int winlog_open_folder(const char *root);                    /* opens it in Explorer; 1 = opened */
