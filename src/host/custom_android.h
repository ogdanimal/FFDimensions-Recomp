/* Custom asset import on Android (custom_android.c): the system picker + copy, then custom_import; called from settings_ui.c */
#pragma once
#ifdef __ANDROID__
#include "pixassets.h"
void custom_android_start(int page);     /* the "Import custom assets" row's A; page: the caller shows the progress and the result itself */
int custom_android_progress(int *pct);   /* 0 choosing, 1 copying, 2 importing; pct of that step */
int custom_android_result(const pa_report_t **r);  /* after start(1): 0 not yet, 2 imported, 3 failed (r->error), 4 nothing chosen; once */
const char *custom_android_line(void);   /* the row's text while it runs or after a failure; NULL = the normal text */
void custom_android_poll(void);          /* every frame: applies a finished import */
int custom_android_running(void);
void custom_android_tidy(void);          /* once at the start: the copies of an import that was cut off (the app was closed) */
#endif
