/* Name entry text box (window host only; textbox.c). */
#pragma once
#include <stdint.h>

enum { TEXTBOX_BACKSPACE = 1, TEXTBOX_ENTER, TEXTBOX_CANCEL, TEXTBOX_PAGE };  /* PAGE: other letters */

void textbox_open(const char *def, int max_len);  /* from jni_edit_open */
/* a run code (Dimensional Job Fiesta, the settings menu): 8 x 4 keys, only the characters a code has; "FFD-" and the dashes come by themselves. done gets
 * the whole code, or NULL = cancelled. The caller sends the buttons (textbox_pad) and keys: padui_modal stays as it is */
void textbox_open_code(const char *def, void (*done)(const char *code));
int textbox_active(void);
void textbox_input(const char *utf8);             /* SDL_EVENT_TEXT_INPUT */
void textbox_key(int key);
void textbox_click(float x, float y);
int textbox_key_at(float x, float y);            /* x, y 0..1 of the window: 1 = a letter or button of the open box, 0 = none there, -1 = no box; any thread */
void textbox_pad(int pb_button);                  /* gamepad / arrows (padui_modal while open): PB_* from runtime.h */             /* window pixels: OK, Cancel, or outside = cancel */
void textbox_draw(int win_w, int win_h, uint32_t frame);  /* after render(), before gl1_gpu_end_frame */
/* the naming page of the controller look (namepage.c): shown instead of the box when open() says so. The text and its rules stay here */
typedef struct {
    int (*open)(void);                            /* 0 = not now: the box */
    void (*pad)(int pb_button);
    void (*click)(float x, float y);
    void (*draw)(int win_w, int win_h);
    void (*close)(void);                          /* the scene is over */
} textbox_page_t;
extern const textbox_page_t *textbox_page;        /* NULL (ffd-headless) = always the box */
int textbox_paged(void);
const char *textbox_text(void);
void textbox_set(const char *text);               /* a whole name; the first letter typed begins a new one */
int textbox_modify(int small);                    /* the last kana: its marks, or small; 0 = it has none */
