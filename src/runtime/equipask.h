/* Equipment page: a question before all gear comes off (equipask.c) */
#ifndef EQUIPASK_H
#define EQUIPASK_H
#include "cui_eng.h"
#ifdef FFD_V113
#define equipask_widget equipask_widget113
#define equipask_page equipask_page113
#endif
void equipask_widget(cui_hook_t c);  /* the end of MenuClass::MoveWidget (0x3fadfc) */
int equipask_page(void);             /* the page is up: the hooks run in every look (ctrlui_on_page) */
#endif
