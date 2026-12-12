#pragma once
void controls_page_draw(int win_w, int win_h);  /* after promptbar_draw(): the host "Controls" row on the Help list and the Controls page; no-op unless ctrlui_active() */
void controls_page_open(void);
int controls_page_active(void);
