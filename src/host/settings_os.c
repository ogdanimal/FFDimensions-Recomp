/* The system language (SDL locales): window host only, kept out of settings.c so the headless host needs no SDL. */
#include "settings.h"
#include "../runtime/runtime.h"

#include <SDL3/SDL.h>

int settings_os_language(void) {
    static int cached = -1;
    if (cached >= 0) return cached;
    int count = 0, lang = 1;
    SDL_Locale **loc = SDL_GetPreferredLocales(&count);
    for (int i = 0; loc && i < count; i++) {
        const char *l = loc[i]->language, *c = loc[i]->country ? loc[i]->country : "";
        if (!l) continue;
        int code = -1;
        if (!SDL_strcasecmp(l, "ja")) code = 0;
        else if (!SDL_strcasecmp(l, "en")) code = 1;
        else if (!SDL_strcasecmp(l, "fr")) code = 2;
        else if (!SDL_strcasecmp(l, "es")) code = LANG_ES;  /* the Spanish pack (langpack.c) */
        else if (!SDL_strcasecmp(l, "ko")) code = 8;
        else if (!SDL_strcasecmp(l, "zh"))  /* Traditional for a Hant script (macOS: zh-Hant-TW) or Taiwan, Hong Kong, Macau */
            code = SDL_strcasestr(c, "Hant") || SDL_strcasestr(c, "TW") || SDL_strcasestr(c, "HK") || SDL_strcasestr(c, "MO") ? 7 : 6;
        if (code >= 0) { lang = code; break; }  /* the first preferred language the game has */
    }
    if (loc) rt_log("settings: system locale %s%s%s -> language %d\n", count > 0 && loc[0]->language ? loc[0]->language : "?",
                    count > 0 && loc[0]->country ? "_" : "", count > 0 && loc[0]->country ? loc[0]->country : "", lang);
    SDL_free(loc);
    return cached = lang;
}

int settings_language(void) { return g_settings.language >= 0 ? g_settings.language : settings_os_language(); }
