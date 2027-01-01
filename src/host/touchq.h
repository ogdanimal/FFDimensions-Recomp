/* Mouse / finger -> game touch for both window hosts (1.2.0 main_sdl.c, 1.1.3 src/v113/main_win.c). The game samples touches in a 30 Hz logic
 * tick, so a down and an up inside one tick would be lost (docs/decomp/INPUT.md; a real Android tap is that fast): each up is held until 60 ms
 * after its down, and until the game has really looked (12-31: a frame that takes longer than that, and a quick tap was lost), but for no longer than 300 ms. Moved from main_sdl.c 12-10 (the 1.1.3 host passed taps straight through and lost real taps on the RP5). */
#pragma once
#include <stdint.h>

void touchq_push(int action, float x, float y);  /* 0 down, 1 move, 2 up; window pixels */
extern int (*touchq_filter)(int action, float x, float y);  /* NULL = none (promptbar.c sets it) */
/* Hand the queued events to deliver() in order, up to an up that is still too early (kept for the next call). Once per frame, before render. */
void touchq_flush(uint64_t now_ms, void (*deliver)(int action, float x, float y));
/* What the game knows of the finger (MtxTouchPanel: SetData 0x37f7bc / 0x7bd54 notes, Update 0x37f858 / 0x7bdd4 looks, once a step): TOUCHQ_NEW = a press it has
 * not looked at yet (+0x54), TOUCHQ_HELD = at its last look the finger was down (+0x06). None registered: the 60 ms alone */
enum { TOUCHQ_NEW = 1, TOUCHQ_HELD = 2 };
void touchq_set_look(int (*look)(void));
void touchq_clear(void);  /* drop what came in while the game was paused */
/* M's RP5 pass 12-20: end the press the game holds WITHOUT a release. B (1.2.0 decomp): on the field ANY release of finger 0 is the A key
 * (FieldClass::SetTriggerKeyPush), wherever the finger is, so a fake up opened the inn bed's "rest?" box. The game's own resetTouch
 * native (MtxTouchPanel::Clear) ends it with no release: the queued events are dropped and the reset runs at the start of the next flush
 * (before the frame's render, between logic ticks). The host registers its engine's resetTouch once */
void touchq_set_reset(void (*reset)(void));
void touchq_cancel(void);
