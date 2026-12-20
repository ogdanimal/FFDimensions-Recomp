/* Custom asset import on Android (custom_android.c): the system picker + copy, then custom_import; called from settings_ui.c */
#pragma once
#ifdef __ANDROID__
void custom_android_start(void);         /* the "Import custom assets" row's A */
const char *custom_android_line(void);   /* the row's text while it runs or after a failure; NULL = the normal text */
void custom_android_poll(void);          /* every frame: applies a finished import */
int custom_android_running(void);
#endif
