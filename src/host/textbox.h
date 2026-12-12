/* Name entry text box (window host only; textbox.c). */
#pragma once
#include <stdint.h>

enum { TEXTBOX_BACKSPACE = 1, TEXTBOX_ENTER, TEXTBOX_CANCEL };

void textbox_open(const char *def, int max_len);  /* from jni_edit_open */
int textbox_active(void);
void textbox_input(const char *utf8);             /* SDL_EVENT_TEXT_INPUT */
void textbox_key(int key);
void textbox_click(float x, float y);
void textbox_pad(int pb_button);                  /* gamepad / arrows (padui_modal while open): PB_* from runtime.h */             /* window pixels: OK, Cancel, or outside = cancel */
void textbox_draw(int win_w, int win_h, uint32_t frame);  /* after render(), before gl1_gpu_end_frame */
