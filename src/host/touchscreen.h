/* A finger event of SDL: from a screen, or from a trackpad? Both window hosts ask before anything counts it. */
#pragma once
#include <SDL3/SDL.h>
/* how many fingers SDL knows on that screen now (at least this one); 0 = no screen: a trackpad's fingers rest there while another one clicks */
static inline int touch_known(const SDL_TouchFingerEvent *e) {
    if (SDL_GetTouchDeviceType(e->touchID) != SDL_TOUCH_DEVICE_DIRECT) return 0;
    int n = 0;
    SDL_free(SDL_GetTouchFingers(e->touchID, &n));
    return n > 0 ? n : 1;
}
