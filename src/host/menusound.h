/* The sounds of our own pages (owner 12-23): the game's cursor sound for moving, choosing and going back, its "not possible" on a greyed row. The game cannot
 * play them there: no logic tick runs while the settings are open and prelude.c fades its stream out. So a small player of our own, from the playing version's
 * main.obb (snd2_<id>.dat), nothing shipped. The game's own screens keep the game's way (padui.c cursor_se). */
#pragma once
enum { MS_MOVE = 1, MS_HEAL = 2, MS_NO = 3, MS_SHOP = 4, MS_IDS };  /* the game's ids, the same in 1.2.0 and 1.1.3: 2 = an item or a spell that heals
    (MenuClass::ItemEffect, UseMagic), 4 = bought or sold in a shop (ShopFuncItemBuyItem, BuyMagic, SealItem); for our two cheats (owner 12-28) */
typedef struct {
    const char *obb;
    float (*volume)(void);    /* the master volume, 0..1 */
    int (*se_level)(void);    /* the game's Config: Sound effects, 0..100 */
} menusound_host_t;
void menusound_init(const menusound_host_t *h, int mute);  /* mute: no device is opened, the calls only log (FFD_LOG_MENU) */
void menusound_hold(int ms);                               /* nothing for so long: the game itself has just played one for the same press */
void menusound(int id);                                    /* at once; one still playing starts again */
