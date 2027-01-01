/* cui_eng.h: the engine interface of the controller UI (src/runtime/padui.c). docs/V113-CTRLUI.md section 2, step a2a.
 *
 * padui.c holds the host logic (focus targets, navigation, pulses). Everything that depends on the engine goes through this header:
 *   - guest memory: cui_rd8/16/32/f/_ptr, cui_wr8/32/f/_ptr, cui_hptr (host pointer into guest memory, for in-place int/float
 *     arrays), cui_cstr, cui_ptr_size (4 on the 1.1.3 guest, 8 on 1.2.0);
 *   - struct offsets: cui_off(CUI_<STRUCT>_<HEX>), one named id per 1.2.0 struct field (list below, X-macro CUI_OFFSETS: id, 1.2.0 value,
 *     1.1.3 value; `?` = not yet known, filled in step a2b from docs/decomp/V113-CTRLUI-B48.md);
 *   - image addresses and guest functions: cui_img(CUI_IMG_*), cui_call / cui_call_nested(CUI_FN_*), cui_img_off(addr);
 *   - key words (cui_write_bits), touch injection (cui_touch_ok / cui_touch), canvas size (cui_surface_w / _h),
 *     hook arguments (cui_hook_arg / cui_hook_set_arg / cui_hook_lr), label width (cui_str_width).
 * Addresses are uint64_t on both engines. This header holds both sides: 1.2.0 (host pointers, inline) and, under FFD_V113, the 1.1.3 side (flat guest map, g32 hooks; non-inline parts in src/v113/cui_eng113.c). The struct-name part of an id is the variable padui.c reads it from (GAME = GameClass, MENU = MenuClass at GAME+0x34460,
 * ITEM = MenuItem / MenuWidget item, BATTLE = BattleClass at GAME+0x44d80, FIELD = FieldClass at GAME+0x350d0, ZONE = MenuClass touch zone).
 * The number after the comment is the number of padui.c uses. */
#ifndef CUI_ENG_H
#define CUI_ENG_H
#include "runtime.h"
#include <stdint.h>
#include <string.h>

#ifdef FFD_V113
#include "../v113/g32.h"
#define CUI_TGT_MENU_SLOT 0x30  /* InitTargetCursor: the menu widget slot [sp + ..] (0x20 on 1.2.0) */
#define CUI_BTN_SIZE 0xb0       /* the battle name pill: operator new size (0xc0 on 1.2.0) */
#define CUI_UNK 0x100000000ull  /* 1.1.3 offset not known yet (step a2b-2): cui_off yields an address >= 2^32, which every 1.1.3 rd/wr/hptr treats as "unknown id" */
#else
#define CUI_TGT_MENU_SLOT 0x20
#define CUI_BTN_SIZE 0xc0
#define CUI_UNK 0
#endif

/* struct offsets: X(id, v120, v113) */
#define CUI_OFFSETS(X) \
    /* APP */ \
    X(CUI_APP_HELD, 0x2c, 0x20)  /* 2 */ \
    X(CUI_APP_TRIG, 0x30, 0x24)  /* 2 */ \
    /* BATTLE */ \
    X(CUI_BATTLE_6DE8, 0x6de8, 0x63c4)  /* 3 */ \
    X(CUI_BATTLE_6DFC, 0x6dfc, 0x63d8)  /* finding 15 (B): 3 = the results are up (BattleScaduleWinDraw runs) */ \
    X(CUI_BATTLE_6DF4, 0x6df4, 0x63d0)  /* finding 23 (B80): the result state, 2 = the spoils page */ \
    X(CUI_BATTLE_7E30, 0x7e30, 0x73d8)  /* finding 23 (B77): the spoils' item ids (10; counts + 0x28) */ \
    X(CUI_BATTLE_7E0C, 0x7e0c, 0x73b4)  /* finding 15: the AP won (> 0: the top results window has a third row; B) */ \
    X(CUI_BATTLE_6E0D, 0x6e0d, 0x63e9)  /* 1 */ \
    X(CUI_BATTLE_6E18, 0x6e18, 0x63f4)  /* 1 */ \
    X(CUI_BATTLE_EQLIST, 0x6e68, 0x6424)  /* finding 10 (B): the battle equip change's JobsMenuEquipList */ \
    X(CUI_BATTLE_6E70, 0x6e70, 0x6428)  /* #16 B5: the equip change's menu holder (DrawBattleMenuEquipChange: its MenuWidget at +EQMENU_W) */ \
    X(CUI_EQMENU_W, 0x190, 0x104)  /* #16 B5: ... the MenuWidget inside it */ \
    X(CUI_EQLIST_HAND, 0xb0, 0x98)  /* its current hand (0 R, 1 L) */ \
    X(CUI_EQLIST_ACT, 0xa8, 0x94)  /* issue #24: the character (BTLACT pointer) */ \
    X(CUI_BTLACT_EQUIP, 0x164, 0x160)  /* issue #24: its items in hand (int, R / L), 0 = none */ \
    X(CUI_GAME_ITEMS, 0x25380, 0x243d8)  /* issue #24: the item table (GetItemData), its stride, the flags' low byte: bit 2 = can be used in a battle */ \
    X(CUI_ITEMDATA_SIZE, 0x60, 0x58) \
    X(CUI_ITEMDATA_FLAGS, 0x20, 0x18) \
    X(CUI_EQMENU_CUR, 0x198, 0x108)  /* issue #24: the equip change's menu holder: its current widget (the list or the header) */ \
    X(CUI_EQLIST_ROWS, 0x5a0, 0x528)  /* issue #24: the equip change's item list in the battle's lists (CUI_BATTLE_6E50) */ \
    X(CUI_ROW_SIZE, 0x18, 0x14)  /* issue #24: a list row's size, its item id */ \
    X(CUI_ROW_ID, 0x10, 0xc) \
    X(CUI_EQLIST_TX, 0x58, 0x4c)  /* #16 B5: its TouchUp's tap x (item-local float) */ \
    X(CUI_MIITEM_LOOK, 0xa4, 0x94)  /* #16: JobsMenuMemberInfoItem's look (0 DrawMemberInfo, 1 Sub, 2 Sub2) */ \
    X(CUI_BATTLE_6E20, 0x6e20, 0x63f8)  /* 1 */ \
    X(CUI_BATTLE_6E34, 0x6e34, 0x6408)  /* 1 */ \
    X(CUI_BATTLE_6E40, 0x6e40, 0x6410)  /* 1 */ \
    X(CUI_BATTLE_6E38, 0x6e38, 0x640c)  /* 1 */ \
    X(CUI_BATTLE_6E50, 0x6e50, 0x6418)  /* 2 */ \
    X(CUI_BATTLE_6E58, 0x6e58, 0x641c)  /* 1 */ \
    X(CUI_BATTLE_6E60, 0x6e60, 0x6420)  /* 1 */ \
    X(CUI_BTLACT_2B4, 0x2b4, 0x2a8)     /* issue #16 (B): a member's (BTLACT) command ids, int, -1 ends (max 64) */ \
    X(CUI_BTLACT_SEL, 0x474, 0x454)     /* issue #16 (B, BATTLEMENU-B.md 4): the member's selection block (cleared on a chosen command), its length */ \
    X(CUI_BTLACT_SEL_LEN, 0x60, 0x50)   \
    X(CUI_BTLACT_NSEL, 0x478, 0x458)    /* the chosen targets: count (int), group (u32 each), target (pointer each), target slot (u32 each) */ \
    X(CUI_BTLACT_SGRP, 0x490, 0x470)    \
    X(CUI_BTLACT_SPTR, 0x4a0, 0x480)    \
    X(CUI_BTLACT_SID, 0x4c0, 0x490)     \
    X(CUI_BATTLE_ACTS, 0x1a8, 0x180)    /* the BTLACT array (the members' slots) and its stride */ \
    X(CUI_BTLACT_SIZE, 0x840, 0x780)    \
    X(CUI_BATTLE_6E28, 0x6e28, 0x63fc)  /* the chosen command */ \
    X(CUI_BATTLE_6E2D, 0x6e2d, 0x6401)  \
    X(CUI_BATTLE_6E30, 0x6e30, 0x6404)  \
    X(CUI_BATTLE_7C58, 0x7c58, 0x720c)  \
    X(CUI_BATTLE_7C5C, 0x7c5c, 0x7210)  /* the target slot (SetSelectTarget) */ \
    X(CUI_BATTLE_7C60, 0x7c60, 0x7214)  /* the target (BTLACT pointer) */ \
    X(CUI_BATTLE_7C4C, 0x7c4c, 0x7200)  /* 1 */ \
    X(CUI_BATTLE_7C54, 0x7c54, 0x7208)  /* 1: the target group InitTargetCursor was called with (1.1.3: its literal pool, 12-11) */ \
    X(CUI_BATTLE_7C6D, 0x7c6d, 0x721d)  /* 1: TopMessageDraw's text buffer (B60) */ \
    X(CUI_BATTLE_7D74, 0x7d74, 0x7324)  /* 1: TopMessageDraw's icon id, -1 = none (B60) */ \
    X(CUI_BATTLE_7D78, 0x7d78, 0x7328)  /* 1: bottom message u8 up / u8 done (Start / EndBottomMessage; 1.1.3: Ghidra literal pool DAT_0008e8dc = file 0x7e8dc, issue #2) */ \
    X(CUI_BATTLE_7DE8, 0x7de8, 0x7390)  /* 2 */ \
    X(CUI_BATTLE_7E84, 0x7e84, 0x742c)  /* 1 */ \
    X(CUI_BATTLE_7E88, 0x7e88, 0x7430)  /* 1 */ \
    X(CUI_BATTLE_7FE8, 0x7fe8, 0x74e8)  /* 4 */ \
    X(CUI_BATTLE_7FEC, 0x7fec, 0x74ec)  /* 3 */ \
    X(CUI_BATTLE_7FF0, 0x7ff0, 0x74f0)  /* 4 */ \
    /* CAP (scroll bar cap rect record) */ \
    X(CUI_CAP_8, 0x8, 0x8)  /* 2 */ \
    /* CHAR */ \
    X(CUI_CHAR_4, 0x4, 0x4)  /* 1: the party slot, for the log (the ready queue's entries read it at the same place) */ \
    /* DRAWER */ \
    X(CUI_DRAWER_B0, 0xb0, 0xa0)  /* 1 */ \
    /* FIELD */ \
    X(CUI_FIELD_3A8_LINE, 0x4, 0x4)  /* 1 */ \
    X(CUI_FIELD_3A8_STRIDE, 0x8, 0x8)  /* 1 */ \
    X(CUI_FIELD_390, 0x390, 0x348)  /* 1 */ \
    X(CUI_FIELD_39C, 0x39c, 0x354)  /* 1 */ \
    X(CUI_FIELD_3A8, 0x3a8, 0x360)  /* 1 */ \
    X(CUI_FIELD_DC10, 0xdc10, 0xbf00)  /* 1 */ \
    X(CUI_FIELD_E46C, 0xe46c, 0xc354)  /* 1 */ \
    X(CUI_FIELD_DC33, 0xdc33, 0xbf23)  /* the map has a mini map, shown now (IsMiniMapVisible) */ \
    X(CUI_GAME_1A15C, 0x1a15c, 0x191e4)  /* the game's Config: Display minimap */ \
    X(CUI_FIELD_E598, 0xe598, 0xc480)  /* story flags 32..63 of type 1, group 4 (GetFlagValue); bit 23 = flag1[55]: Light and Dark have joined */ \
    X(CUI_FIELD_FBE0, 0xfbe0, 0xd87c)  /* 1 */ \
    X(CUI_FIELD_FBE8, 0xfbe8, 0xd880)  /* 1 */ \
    X(CUI_FIELD_FBF0, 0xfbf0, 0xd884)  /* 1 */ \
    X(CUI_FIELD_FC00, 0xfc00, 0xd88c)  /* 1 */ \
    X(CUI_FIELD_FC08, 0xfc08, 0xd890)  /* 1 */ \
    /* GAME */ \
    X(CUI_GAME_SOUND, 0xb0, 0xa0)  /* 1 */ \
    X(CUI_GAME_169E8, 0x169e8, 0x15da0)  /* 1 */ \
    X(CUI_GAME_16A0C, 0x16a0c, 0x15dbc)  /* 3 */ \
    X(CUI_GAME_172F8, 0x172f8, 0x164dc)  /* 1 */ \
    /* W #11 (ctrlui_w.c): MenuClass list fields for the shop rows (1.1.3: the 1.2.0 offsets - 0x94, as +0xbf4 -> +0xb60) */ \
    X(CUI_MENU_BEC, 0xbec, 0xb58)  /* SetScroll's layout record */ \
    X(CUI_MENU_BF0, 0xbf0, 0xb5c)  /* the list view's top */ \
    X(CUI_MENU_BFC, 0xbfc, 0xb68)  /* the list's columns */ \
    X(CUI_MENU_BE8, 0xbe8, 0xb54)  /* the list's rows */ \
    X(CUI_MENU_8A4, 0x8a4, 0x810)  /* the widget table (32 x 0x18: id, x, y, w, h, flags) */ \
    /* W #11 (ctrlui_w.c): the title */ \
    X(CUI_GAME_169F8, 0x169f8, 0x15da8)  /* the title logo position (x, y floats; 1.1.3 TitleSceneDraw literal pool) */ \
    X(CUI_GAME_169E4, 0x169e4, 0x15d9c)  /* the title's clock: ticks since it began, 0 while the wipe before it runs (TitleScene 0x3daaf0 / 0xbd880) */ \
    X(CUI_GAME_17654, 0x17654, 0x16730)  /* the title menu entry count (SetTitleSceneSelectMode) */ \
    X(CUI_GAME_1766C, 0x1766c, 0x16748)  /* its entries' ids (2 Resume, 1 Load Game, 0 New Game, 6 Help) */ \
    X(CUI_GAME_17648, 0x17648, 0x16724)  /* the id of the entry chosen last (TitleScene, state 3) */ \
    X(CUI_GFX_4AC, 0x4ac, 0x4a0)  /* MtxGraphics3D: the colour FillRect uses */ \
    X(CUI_TBTN_74, 0x74, 0x68)  /* JobsMenuButton: the label colour */ \
    X(CUI_GAME_17540, 0x17540, 0x16640)  /* 1 */ \
    X(CUI_GAME_175F8, 0x175f8, 0x166dc)  /* 6 */ \
    X(CUI_GAME_343C0, 0x343c0, 0x31ff8)  /* the magic data table (GetMgcData: table + id * stride; B60 b8da0c0) */ \
    X(CUI_GAME_17634, 0x17634, 0x16710)  /* 1 */ \
    X(CUI_GAME_19FE0, 0x19fe0, 0x190c0)  /* 1 */ \
    X(CUI_GAME_MENU, 0x34460, 0x3204c)  /* 74 */ \
    X(CUI_GAME_FIELD, 0x350d0, 0x32c08)  /* 2 */ \
    X(CUI_GAME_BATTLE, 0x44d80, 0x40518)  /* 3 */ \
    X(CUI_GAME_4D968, 0x4d968, 0x48544)  /* 3 */ \
    X(CUI_GAME_4DE00, 0x4de00, 0x488a4)  /* 1 */ \
    X(CUI_GAME_343E8, 0x343e8, 0x32010)  /* owner 12-14 (B): the command-ability records (GetCommandAbilityData 0x3e27ac / 0xc3648), +0 = name */ \
    X(CUI_GAME_4DE60, 0x4de60, 0x488dc)  /* 1 */ \
    X(CUI_GAME_4DEE8, 0x4dee8, 0x48934)  /* 1 */ \
    X(CUI_GAME_4DEF0, 0x4def0, 0x48938)  /* 14 */ \
    X(CUI_GAME_4DF10, 0x4df10, 0x4894c)  /* the last window's answer: 100 = Yes or OK, 101 = No */ \
    X(CUI_GAME_4DEF4, 0x4def4, 0x4893c)  /* 1 (finding 18b: the dialog type, 1 = Yes / No) */ \
    X(CUI_GAME_4E0C8, 0x4e0c8, 0x48a58)  /* 14 */ \
    X(CUI_GAME_4E0EC, 0x4e0ec, 0x48a7c)  /* 4 */ \
    X(CUI_GAME_4E0F0, 0x4e0f0, 0x48a80)  /* the save list's row */ \
    X(CUI_GAME_4E0F8, 0x4e0f8, 0x48a88)  /* 2 */ \
    X(CUI_GAME_7BFD8, 0x7bfd8, 0x74f18)  /* 2 */ \
    /* ITEM */ \
    X(CUI_ITEM_8, 0x8, 0x4)  /* 11 */ \
    X(CUI_ITEM_C, 0xc, 0x8)  /* 4 */ \
    X(CUI_ITEM_D, 0xd, 0x9)  /* 5 */ \
    X(CUI_ITEM_12, 0x12, 0xe)  /* 7 */ \
    X(CUI_ITEM_14, 0x14, 0x10)  /* 3 */ \
    X(CUI_ITEM_18, 0x18, 0x14)  /* 1 */ \
    X(CUI_ITEM_28, 0x28, 0x1c)  /* 8 */ \
    X(CUI_ITEM_2C, 0x2c, 0x20)  /* 7 */ \
    X(CUI_ITEM_30, 0x30, 0x24)  /* 9 */ \
    X(CUI_ITEM_34, 0x34, 0x28)  /* 6 */ \
    X(CUI_ITEM_4C, 0x4c, 0x40)  /* W v0.1.5: MenuItem content height (CalcScrollMin: scroll while it exceeds +0x34; 1.1.3 = the -0xc shift of +0x28..+0x50) */ \
    X(CUI_ITEM_50, 0x50, 0x44)  /* 2 */ \
    X(CUI_ITEM_54, 0x54, 0x48)  /* 2 */ \
    X(CUI_ITEM_78, 0x78, 0x6c)  /* 1 */ \
    X(CUI_ITEM_A4, 0xa4, 0x94)  /* 6 */ \
    X(CUI_ITEM_74, 0x74, 0x68)  /* B69: JobsMenuButton label colour (SetColor 0x3ac744; 1.1.3 `ldr r2, [r4, #0x68]` 0x9e194) */ \
    X(CUI_ITEM_A8, 0xa8, 0x98)  /* 7 */ \
    X(CUI_ITEM_AC, 0xac, 0x9c)  /* 1 */ \
    X(CUI_ITEM_B0, 0xb0, 0xa0)  /* 1 */ \
    X(CUI_ITEM_B4, 0xb4, 0xa4)  /* 3 */ \
    X(CUI_ITEM_B8, 0xb8, 0xa8)  /* 3: the list header flag (padui) */ \
    X(CUI_ITEM_MB8, 0xb8, 0xa0)  /* 3: the MemberInfoItem row hand (ctrlui_hooks.c 0x3ae7fc), split from B8 on 1.1.3 */ \
    X(CUI_ITEM_B9, 0xb9, 0xa1)  /* 2 */ \
    X(CUI_ITEM_C0, 0xc0, 0xb0)  /* 4 */ \
    X(CUI_ITEM_C8, 0xc8, 0xb4)  /* the list's row array (B60) */ \
    X(CUI_ITEM_D0, 0xd0, 0xb8)  /* 1 */ \
    X(CUI_ITEM_D4, 0xd4, 0xbc)  /* 1 */ \
    X(CUI_ITEM_D8, 0xd8, 0xc0)  /* 1 */ \
    X(CUI_ITEM_DC, 0xdc, 0xc4)  /* 1 */ \
    X(CUI_ITEM_F8, 0xf8, 0xe0)  /* 7 */ \
    /* LIST */ \
    X(CUI_LIST_C8, 0xc8, 0xb4)  /* 1 */ \
    /* MENU */ \
    X(CUI_MENU_10, 0x10, 0x10)  /* 21 */ \
    X(CUI_MENU_14, 0x14, 0x14)  /* 2 */ \
    X(CUI_MENU_20, 0x20, 0x20)  /* W v0.1.5: the main menu's selected entry (DrawMainMenu's pick title; fields below 0x300 match, B50) */ \
    X(CUI_MENU_24, 0x24, 0x24)  /* shop: the row in the list */ \
    X(CUI_MENU_28, 0x28, 0x28)  /* 1 */ \
    X(CUI_MENU_30, 0x30, 0x30)  /* issue #6: the field target pick's keypad cursor (member index; checked on both engines) */ \
    X(CUI_MENU_38, 0x38, 0x38)  /* 1 */ \
    X(CUI_MENU_44, 0x44, 0x44)  /* 1 */ \
    X(CUI_MENU_40, 0x40, 0x40)  /* 7 */ \
    X(CUI_MENU_2B4, 0x2b4, 0x2b4)  /* 1 */ \
    X(CUI_MENU_2BC, 0x2bc, 0x2bc)  /* 1 */ \
    X(CUI_MENU_2C4, 0x2c4, 0x2c4)  /* 1 */ \
    X(CUI_MENU_2C8, 0x2c8, 0x2c8)  /* the Item page: how many places the list has (ItemFunc) */ \
    X(CUI_MENU_NAME_DEF, 0x5d8, 0x5d8)  /* the naming scene (Set_NameInputData 0x409c30): the default name */ \
    X(CUI_MENU_NAME_WHO, 0x5e0, 0x5dc)  /* whose */ \
    X(CUI_MENU_NAME_TEXT, 0x5e8, 0x5e4)  /* the description */ \
    X(CUI_MENU_300, 0x300, 0x300)  /* shop: 1 = there is something to sell */ \
    X(CUI_MENU_88C, 0x88c, 0x7f8)  /* 3 */ \
    X(CUI_MENU_BB0, 0xbb0, 0xb1c)  /* the touch zone that is held */ \
    X(CUI_MENU_BA8, 0xba8, 0xb14)  /* .. that was let go in this tick */ \
    X(CUI_MENU_890, 0x890, 0x7fc)  /* 3 */ \
    X(CUI_MENU_ZONES, 0x8a4, 0x810)  /* 4 */ \
    X(CUI_MENU_BD4, 0xbd4, 0xb40)  /* the top window's slide (another hero) */ \
    X(CUI_MENU_BE4, 0xbe4, 0xb50)  /* 1 */ \
    X(CUI_MENU_BF4, 0xbf4, 0xb60)  /* 3 */ \
    X(CUI_MENU_BF8, 0xbf8, 0xb64)  /* 2 */ \
    X(CUI_MENU_C10, 0xc10, 0xb78)  /* 1 */ \
    X(CUI_MENU_C18, 0xc18, 0xb7c)  /* 1; 1.1.3 0xb7c (issue #6, 12-13: the drawn widget found there; 0xb74 read 0, W9 never applied on 1.1.3) */ \
    X(CUI_MENU_C48, 0xc48, 0xb94)  /* 4 */ \
    X(CUI_MENU_C58, 0xc58, 0xba4)  /* 2 */ \
    X(CUI_MENU_C5C, 0xc5c, 0xba8)  /* 2 */ \
    X(CUI_MENU_C60, 0xc60, 0xbac)  /* 3 */ \
    X(CUI_MENU_C64, 0xc64, 0xbb0)  /* 1 */ \
    X(CUI_MENU_C68, 0xc68, 0xbb4)  /* 4 */ \
    X(CUI_MENU_C6C, 0xc6c, 0xbb8)  /* 4 */ \
    /* NODE */ \
    X(CUI_NODE_ITEM, 0x10, 0x8)  /* 5 */ \
    /* OWNER */ \
    X(CUI_OWNER_ITEM, 0x10, 0x8)  /* 2 */ \
    X(CUI_OWNER_EC, 0xec, 0xc8)  /* 2 */ \
    /* WHO (the battle character record at BattleClass+0x6e20) */ \
    X(CUI_WHO_8, 0x8, 0x8)  /* 2 */ \
    X(CUI_WHO_MPMAX, 0x34, 0x30)  /* BTLACT MP max (B60) */ \
    X(CUI_WHO_MP, 0x38, 0x34)  /* BTLACT MP (B60) */ \
    X(CUI_WHO_HOME, 0x63c, 0x5ec)  /* BTLACT home x, int (B61) */ \
    X(CUI_WHO_OBJ, 0x648, 0x5f8)  /* BTLACT sprite object pointer (B61) */ \
    X(CUI_OBJ_HX, 0x1c, 0x10)  /* object home x, float */ \
    X(CUI_OBJ_CX, 0x28, 0x1c)  /* object current x, float */ \
    X(CUI_OBJ_DX, 0xb8, 0x98)  /* object drawn x (current + hit shake, written once per logic step), float */ \
    X(CUI_OBJ_MOV, 0x178, 0x12c)  /* object moving byte */ \
    X(CUI_OBJ_MS, 0x184, 0x138)  /* object move start x, float */ \
    X(CUI_OBJ_MT, 0x190, 0x144)  /* object move target x, float */ \
    /* PANEL */ \
    X(CUI_PANEL_50, 0x50, 0x44)  /* 1 */ \
    X(CUI_PANEL_54, 0x54, 0x48)  /* 1 */ \
    X(CUI_PANEL_A8, 0xa8, 0x94)  /* 1: the children (MenuPanel::TouchDown, 1.1.3 0xe8d46) */ \
    X(CUI_PANEL_B0, 0xb0, 0xa0)  /* 2: the array of children (FormationFunc, 1.1.3 0xda472); the battle drawer's four buttons */ \
    /* ROW */ \
    X(CUI_ROW_STRIDE, 0x18, 0x14)  /* 1 */ \
    /* ROWS */ \
    X(CUI_ROWS_8, 0x8, 0x8)  /* 1 */ \
    /* TP */ \
    X(CUI_TP_REC_POS, 0x5, 0x5)  /* 1: layout.dat is the same file in both versions */ \
    X(CUI_TP_REC_STRIDE, 0x160, 0x160)  /* 1 */ \
    /* VT */ \
    X(CUI_VT_TOUCHDOWN, 0x30, 0x18)  /* 2 */ \
    /* SHOPBG (the DrawShop record: the Buy / Sell label strings) */ \
    X(CUI_SHOPBG_640, 0x640, 0x320)  /* 1 */ \
    X(CUI_SHOPBG_648, 0x648, 0x324)  /* 1 */ \
    /* WIDGET */ \
    X(CUI_WIDGET_20, 0x20, 0x10)  /* 4 */ \
    X(CUI_WIDGET_40, 0x40, 0x24)  /* 1 */ \
    X(CUI_WIDGET_44, 0x44, 0x28)  /* 1 */ \
    X(CUI_WIDGET_48, 0x48, 0x2c)  /* 1 */ \
    /* ZONE */ \
    X(CUI_ZONE_X, 0x4, 0x4)  /* 5 */ \
    X(CUI_ZONE_Y, 0x8, 0x8)  /* 1 */ \
    X(CUI_ZONE_W, 0xc, 0xc)  /* 1 */ \
    X(CUI_ZONE_H, 0x10, 0x10)  /* 1 */ \
    X(CUI_ZONE_14, 0x14, 0x14)  /* 1 */ \
    X(CUI_ZONE_STRIDE, 0x18, 0x18)  /* 4 */ 

#define CUI_ENUM_(n, a, b) n,
#define CUI_ARR_(n, a, b) a,
enum { CUI_OFFSETS(CUI_ENUM_) CUI_OFF_COUNT };
#ifdef FFD_V113
#define CUI_ARR3_(n, a, b) b,
static const uint64_t cui_off113[CUI_OFF_COUNT] = { CUI_OFFSETS(CUI_ARR3_) };
static inline uint64_t cui_off(int id) { return cui_off113[id]; }
#else
static const uint32_t cui_off120[CUI_OFF_COUNT] = { CUI_OFFSETS(CUI_ARR_) };
static inline uint32_t cui_off(int id) { return cui_off120[id]; }
#endif

/* image addresses (offset in the image; 1.2.0 values) */
/* image ids and guest function ids (both engines) */
enum { CUI_IMG_MYAPPLET, CUI_IMG_TD_SLIDEPAD, CUI_IMG_TD_SCROLLBAR, CUI_IMG_TD_LIST, CUI_IMG_TD_PANEL, CUI_IMG_TD_ITEMLIST, CUI_IMG_TD_HBAR, CUI_IMG_ACTIVEPARTY_GOT,
       CUI_IMG_LIST_ROW_ADJ /* W #11: s_ListRowCountAdj (B58) */, CUI_IMG_COUNT };
enum { CUI_FN_HAND_DRAW, CUI_FN_SET_VIEW_ENABLE_ITEM, CUI_FN_RESERVE_SE, CUI_FN_DRAW_STRING, CUI_FN_FONT_SIZE,
       CUI_FN_DRAW_WINDOW /* W #11 */, CUI_FN_RESET_WIDGET /* W #11 */, CUI_FN_TITLE_SELECT_MODE /* W #11 */,
       CUI_FN_MENU_SCROLL_CURSOR /* W #11 */, CUI_FN_LAYOUT_CURSOR /* W #11 */,
       CUI_FN_SET_COLOR /* W v0.1.5 */, CUI_FN_DRAW_LAYOUT /* W v0.1.5 */, CUI_FN_JOB_MASTER /* W v0.1.5 */,
       CUI_FN_START_SELECT_COMMAND /* #16 */, CUI_FN_SET_SELECT_TARGET /* #16 */, CUI_FN_END_BATTLE_MENU /* #16 */,
       CUI_FN_CHECK_BTL_CMD /* #16 */,
       CUI_FN_CREATE_JOB_LIST, CUI_FN_CHANGE_JOB, CUI_FN_EQUIP_FITS_BAG /* anyjob.c */,
       CUI_FN_ERR_ICONS, CUI_FN_ERR_WORD /* 0.9.2: a party row's ailments */,
       CUI_FN_PASSIVE_DATA, CUI_FN_ABILITY_DRAW, CUI_FN_KEY_SELECT /* abilpage.c */,
       CUI_FN_MAGIC_HELP, CUI_FN_USE_SELECT_DRAW /* magicpage.c */,
       CUI_FN_USER_VALUE, CUI_FN_USER_MESSAGE, CUI_FN_JOB_DATA, CUI_FN_SYSTEM_MESSAGE, CUI_FN_FONT_SET_SIZE /* statuspage.c */,
       CUI_FN_START_DIALOG /* equipask.c */, CUI_FN_SET_JOB_STATUS, CUI_FN_INIT_ABILITY_SLOT /* jobwork.c */, CUI_FN_COUNT };
#ifdef FFD_V113
/* ---- 1.1.3 side (guest = flat 32-bit map at g_base, hooks = g32 *; implementations of the non-inline parts: src/v113/cui_eng113.c) */
/* TD_*: the vtable slot holds the Thumb function address (bit 0 set; hookmap rows, V) */
static const uint32_t cui_img113[CUI_IMG_COUNT] = {0x28c808, 0xed995, 0xed069, 0xcf865, 0xe8d15, 0xd0e15, 0xed491, 0x289750 /* g_ActivePartyCount GOT slot (B51: R_ARM_GLOB_DAT -> 0x28c0e0) */,
                                                     0x28c6e4 /* W #11: s_ListRowCountAdj */};
static inline uint64_t cui_img(int id) { return (uint64_t)IMG32(cui_img113[id]); }
static inline uint64_t cui_img_off(uint64_t addr) { return addr - G_IMAGE_BASE; }
typedef g32 *cui_hook_t;
uint64_t cui_call(int fn, int nargs, const uint64_t *args);                      /* guest functions are unknown on 1.1.3: logs once, returns 0 */
uint64_t cui_call_nested(cui_hook_t c, int fn, int nargs, const uint64_t *args);
/* Lb1b: per-site register maps (set by the site's hook in cui_eng113.c around the shared case; stored as r+1, 0 = identity). regmap: 1.2.0 x-register N of
 * cui_hook_reg -> 1.1.3 r; argmap: 1.2.0 arg index of cui_hook_arg / set_arg(f) -> 1.1.3 r (0..3) or, for 4.., the outgoing stack slot [sp + 4*(i-4)] */
extern int8_t g_cui_regmap[32], g_cui_argmap[16];
extern uint32_t g_cui_vreg[4];  /* engine-side scratch values a site's fix-up computes for the case (reg target 96..99) */
/* map targets: arg: 0..3 = r0..r3, 4..15 = outgoing stack slot [sp + 4*(t-4)], 32 + r = register r (>= 4); reg: 0..15 = register, 32..95 = the frame word [sp + 4*(t-32)], 96..99 = g_cui_vreg */
static inline int cui_argreg(int i) { return i < 16 && g_cui_argmap[i] > 0 ? g_cui_argmap[i] - 1 : i; }
static inline uint64_t cui_hook_arg(cui_hook_t c, int i) { i = cui_argreg(i); return i >= 32 ? c->r[i - 32] : i < 4 ? c->r[i] : gld32(c->r[13] + 4u * (uint32_t)(i - 4)); }
static inline void cui_hook_set_arg(cui_hook_t c, int i, uint64_t v) { i = cui_argreg(i); if (i >= 32) c->r[i - 32] = (uint32_t)v; else if (i < 4) c->r[i] = (uint32_t)v; else gst32(c->r[13] + 4u * (uint32_t)(i - 4), (uint32_t)v); }
static inline uint64_t cui_hook_lr(cui_hook_t c) { return c->r[14] & ~1u; }
void *cui_cur_hook(void);                                                        /* the guest context for a host-side call outside a hook (cui_eng113.c) */
int cui_str_width(void *hook, uint64_t str);                                     /* no 1.1.3 label measurer yet: 0 */
enum { cui_ptr_size = 4 };
const void *cui_unknown_addr(uint64_t a);   /* an address >= 2^32 (unknown id): logs once, returns a zero buffer (cui_eng113.c) */
#define CUI_KNOWN(a) ((a) < 0x100000000ull)
static inline uint8_t cui_rd8(uint64_t a) { return CUI_KNOWN(a) ? (uint8_t)gld8((gaddr)a) : 0; }
static inline uint16_t cui_rd16(uint64_t a) { return CUI_KNOWN(a) ? (uint16_t)gld16((gaddr)a) : 0; }
static inline int32_t cui_rd32(uint64_t a) { return CUI_KNOWN(a) ? (int32_t)gld32((gaddr)a) : (cui_unknown_addr(a), 0); }
static inline float cui_rdf(uint64_t a) { int32_t v = cui_rd32(a); float f; memcpy(&f, &v, 4); return f; }
static inline uint64_t cui_rd_ptr(uint64_t a) { return (uint32_t)cui_rd32(a); }
static inline void cui_wr8(uint64_t a, uint8_t v) { if (CUI_KNOWN(a)) gst8((gaddr)a, v); else cui_unknown_addr(a); }
static inline void cui_wr32(uint64_t a, int32_t v) { if (CUI_KNOWN(a)) gst32((gaddr)a, (uint32_t)v); else cui_unknown_addr(a); }
static inline void cui_wrf(uint64_t a, float v) { int32_t i; memcpy(&i, &v, 4); cui_wr32(a, i); }
static inline void cui_wr_ptr(uint64_t a, uint64_t v) { cui_wr32(a, (int32_t)(uint32_t)v); }
static inline void *cui_hptr(uint64_t a) { return CUI_KNOWN(a) ? G2H(a) : (void *)cui_unknown_addr(a); }
static inline const char *cui_cstr(uint64_t a) { return CUI_KNOWN(a) ? (const char *)G2H(a) : (const char *)cui_unknown_addr(a); }
/* ---- hook-side machinery of ctrlui_hooks.c on 1.1.3 (step Lb1a). The hook is a g32 call hook (cui113_install in cui_eng113.c): replace = the
 * case returns 1, continue = 0. Registers are r0..r12 / lr / sp of the 32-bit guest; r4..r12 are whatever the site holds (the case code
 * for a site names them). Float arguments are soft-float: the int bits in r0..r3 (cui_hook_argf / set_argf). Only the entry-level cases
 * (Draw entries) run on 1.1.3 so far; the site / invoke / gfx helpers are placeholders that log once until their Lb step lands. */
static inline int cui_regidx(int i) { return i < 32 && g_cui_regmap[i] > 0 ? g_cui_regmap[i] - 1 : i; }
static inline uint64_t cui_hook_reg(cui_hook_t c, int i) { i = cui_regidx(i); return i < 16 ? c->r[i] : i >= 32 && i < 96 ? gld32(c->r[13] + 4u * (uint32_t)(i - 32)) : i >= 96 && i < 100 ? g_cui_vreg[i - 96] : 0; }
static inline void cui_hook_set_reg(cui_hook_t c, int i, uint64_t v) { i = cui_regidx(i); if (i < 16) c->r[i] = (uint32_t)v; else if (i >= 32 && i < 96) gst32(c->r[13] + 4u * (uint32_t)(i - 32), (uint32_t)v); else if (i >= 96 && i < 100) g_cui_vreg[i - 96] = (uint32_t)v; }
/* the guest code of these sites is Thumb: the T bit is set (cui_hook_lr clears it). An lr that is already this address stays as it is: a body called by
 * the host (call_body, g32_call) returns to an ARM stub, and the T bit on that ran the stub as Thumb code, for ever */
static inline void cui_hook_set_lr(cui_hook_t c, uint64_t v) { if ((c->r[14] & ~1u) != (uint32_t)v) c->r[14] = (uint32_t)v | 1u; }
static inline float cui_hook_argf(cui_hook_t c, int i) { uint32_t u = (uint32_t)cui_hook_arg(c, i); float f; memcpy(&f, &u, 4); return f; }
static inline void cui_hook_set_argf(cui_hook_t c, int i, float v) { uint32_t u; memcpy(&u, &v, 4); cui_hook_set_arg(c, i, u); }
static inline uint64_t cui_hook_sp(cui_hook_t c) { return c->r[13]; }
static inline void cui_hook_set_sp(cui_hook_t c, uint64_t v) { c->r[13] = (uint32_t)v; }
static inline void cui_regs_save(cui_hook_t c, uint64_t *sv, int n) { for (int i = 0; i < n; i++) sv[i] = i < 15 ? c->r[i] : 0; }
static inline void cui_regs_restore(cui_hook_t c, const uint64_t *sv, int n) { for (int i = 0; i < n && i < 15; i++) c->r[i] = (uint32_t)sv[i]; }
void cui_hook_call_orig(cui_hook_t c, uint64_t off);   /* run the hooked guest function itself (off = its 1.2.0 address); registers restored after */
enum { CUI_SITE_TARGET_INIT, CUI_SITE_LIST_ROW, CUI_SITE_ENEMY_WIN, CUI_SITE_LIST_DRAW, CUI_SITE_SLIDER_SEG, CUI_SITE_SAVE_ROW, CUI_SITE_COUNT };
enum { CUI_HF_NEW, CUI_HF_BUTTON_CTOR, CUI_HF_ADD_ITEM, CUI_HF_FILL_RECT, CUI_HF_DRAW_ENEMY_PARAM, CUI_HF_RESET_SCISSOR, CUI_HF_DRAW_WINDOW, CUI_HF_ADD_WIDGET, CUI_HF_SET_BTL_CMD, CUI_HF_INIT_TARGET };
uint64_t cui_site(int id);
void cui_hook_invoke(cui_hook_t c, int hf);
void cui_gfx_matrix(cui_hook_t c, uint64_t gfx, int op, float tx);
void cui_gfx_translate(cui_hook_t c, uint64_t gfx, float tx, float ty);
void cui_gfx_scale(cui_hook_t c, uint64_t gfx, float sx, float sy);
void gl1_window_size(int *w, int *h);
static inline void cui_window_size(int *w, int *h) { gl1_window_size(w, h); }
int rt_ws_dx(void);
int rt_ws_full_dx(void);
int rt_msg_shown(void);
int rt_ws_dy(void);
int rt_ui_pushed(void);  /* enhance.c / enhance113.c: how much lower BattleDraw's window block is being drawn right now (order B; 0 = not in it) */
int rt_ws_bdy(void);     /* enhance.c / enhance113.c: how much lower the battle windows sit (order B's dy - the touch panel's lift) */
int rt_bui_lower(void);  /* enhance.c / enhance113.c: F1 "Battle window position: Lower", fixed at battle start */
int rt_bui_large(void);  /* enhance.c / enhance113.c: F1 "Battle window size: Large" in effect now (a battle, pixel scaling): the battle UI in the fit box */
float rt_bui_large_f(void);  /* ... and that box's scale against the fit box (its margin, wsaxis.h ws_large_f); 0 = not in effect */
void padui_hand_draw(cui_hook_t c);   /* padui.c (runtime.h declares the 1.2.0 form only) */
static inline int cui_ws_dx(void) { return rt_ws_dx(); }
static inline int cui_ws_full_dx(void) { return rt_ws_full_dx(); }  /* to the picture's real edge (cui_ws_dx: a menu's margin, at most 16:9) */
static inline int cui_ws_dy(void) { return rt_ws_bdy(); }  /* order B: the battle UI sits dy lower (flush with the bottom edge); + the Pixel-mode push */
#else
static const uint32_t cui_img120[CUI_IMG_COUNT] = {
    0x465268,  /* g_myApplet */
    0x418e44,  /* JobsMenuSlidePad::TouchDown */
    0x4184f4,  /* JobsMenuScrollBar::TouchDown (lists scroll with the d-pad instead) */
    0x3f4278,  /* JobsMenuListControl::TouchDown */
    0x412d00,  /* MenuPanel::TouchDown */
    0x3f583c,  /* JobsMenuItemListControl::TouchDown */
    0x4189b0,  /* JobsMenuHolizontalBar::TouchDown (config volume sliders) */
    0x45ca60,  /* GOT slot of g_ActivePartyCount (ctrlui_hooks.c) */
    0x465138,  /* W #11: s_ListRowCountAdj (.bss; B58: the menu / battle list row count adjust, 0 in the game) */
};
static inline uint64_t cui_img(int id) { return IMG(cui_img120[id]); }
static inline uint64_t cui_img_off(uint64_t addr) { return addr - g_img; }

/* guest functions */
static const uint32_t cui_fn120[CUI_FN_COUNT] = {
    0x3e918c,  /* the game's hand draw (g, x, y, 0x17540 value) */
    0x3f5344,  /* JobsMenuListControl::SetViewEnableItemID(list, cell) */
    0x41a888,  /* SoundCtrlClass::ReserveSE(GAME+0xb0, 1) */
    0x3ad634,  /* GameClass::drawString(gc, str, x, y): top-left anchored (MtxGraphics3D::DrawString anchor 9), the colour set by setColor */
    0x37144c,  /* MtxGraphics3D::GetFontSize(gfx) */
    0x3e1998,  /* W #11: GameClass::DrawWindow(gc, gfx, x, y, w, h, alpha) */
    0x3fae04,  /* W #11: MenuClass::ResetWidget(menu, bool init_items, bool reset_scroll_state) */
    0x3e098c,  /* W #11: GameClass::SetTitleSceneSelectMode(gc) */
    0x40ffa4,  /* W #11: MenuClass::DrawScrollCursor(menu, gfx): the menu's small up / down arrows */
    0x3e8064,  /* W #11: GameClass::DrawLayoutCursor(gc, gfx, kind 1 up / 2 down, x, y): one of those arrows */
    0x3ad5b4,  /* W v0.1.5: GameClass::setColor(gc, rgba) */
    0x3e82a0,  /* W v0.1.5: GameClass::DrawLayoutData(gc, gfx, id, dx, dy) */
    0x40290c,  /* W v0.1.5: MenuClass::check_jobMaster(menu, member, job) */
    0x393dec,  /* #16 (B): BattleClass::StartSelectCommand(B) */
    0x397a70,  /* #16 (B): BattleClass::SetSelectTarget(B, slot) */
    0x38911c,  /* #16 (B): BattleClass::EndBattleMenu(B, bool) */
    0x3921f8,  /* #16: BattleClass::CheckBattleMenuCommand(B, BTLACT &) (through its hook: ctrlui_hooks.c bcmd_hook) */
    0x3f907c,  /* MenuClass::CreateJobList(menu, member) */
    0x3e0f74,  /* GameClass::ChangeJob(gc, member, job): the equipment goes to the bag */
    0x4035c4,  /* MenuClass::IsEquipTakeOffAll(menu, member id): 1 = the bag has room */
    0x396d38,  /* BattleClass::DrawPlayerErrorStatusIcon(B, gfx, BTLACT &, x, y): the ailment signs, 14 apart (the game never calls it) */
    0x396de4,  /* BattleClass::DrawPlayerErrorStatus2Msg(B, gfx, BTLACT &, x, y): one ailment word */
    0x3e245c,  /* GameClass::GetPassiveAbilityData(gc, id): an ability's record */
    0x4100d4,  /* MenuClass::DrawAbilityData(menu, gfx, record or 0, x, y, colour, anchor): its signs and name; 0 = the empty slot's "-" */
    0x403720,  /* MenuClass::MenuKeySelect(menu, index, 1 = Up / Down or 0 = Left / Right, count, wrap): the index a key leads to */
    0x410cfc,  /* MenuClass::DrawMagicHelp(menu, gfx, spell, x, y) */
    0x4107f4,  /* MenuClass::DrawUseSelectChar(menu, gfx, -, -, -, all): the heroes a spell or an item can be used on */
    0x3e7b50,  /* GameClass::SetUserValue(gc, i, v): the number a layout record shows */
    0x3e7b64,  /* GameClass::SetUserMessage(gc, i, str): .. the string */
    0x3e3930,  /* GameClass::GetJobData(gc, job): a job's record */
    0x3e0f00,  /* GameClass::GetSystemMessage(gc, id) */
    0x3701c0,  /* MtxFont::SetSize(font, size, true) */
    0x3edbd0,  /* GameClass::StartDialog(gc, 1 = Yes / No, title or 0, text, -, -, bool): the game's message window; it copies the texts */
    0x3e0f90,  /* GameClass::SetJobStatus(gc, member, 0): stats and ability slots from the levels */
    0x3e3bc8,  /* GameClass::InitMemberAbilitySlot(gc, member, 0): the job's own commands, each at the step the hero knows */
};
/* call a guest function on the current guest thread; cui_call_nested from inside a hook: the registers are restored afterwards */
static inline uint64_t cui_call(int fn, int nargs, const uint64_t *args) { return guest_call(ctx_current(), IMG(cui_fn120[fn]), nargs, args); }
typedef ctx_t *cui_hook_t;  /* what a generated hook receives */
static inline uint64_t cui_call_nested(cui_hook_t c, int fn, int nargs, const uint64_t *args) {
    uint64_t x[32], sp = c->sp, r;
    vreg_t v[32];
    memcpy(x, c->x, sizeof x);
    memcpy(v, c->v, sizeof v);
    r = guest_call(c, IMG(cui_fn120[fn]), nargs, args);
    memcpy(c->x, x, sizeof x);
    memcpy(c->v, v, sizeof v);
    c->sp = sp;
    return r;
}
static inline uint64_t cui_hook_arg(cui_hook_t c, int i) { return c->x[i]; }
static inline void cui_hook_set_arg(cui_hook_t c, int i, uint64_t v) { c->x[i] = v; }
static inline uint64_t cui_hook_lr(cui_hook_t c) { return c->x[30]; }
int rt_str_width(ctx_t *c, uint64_t str);
static inline int cui_str_width(void *hook, uint64_t str) { return rt_str_width((ctx_t *)hook, str); }
static inline void *cui_cur_hook(void) { return ctx_current(); }

/* guest memory (1.2.0: the guest address is a host pointer) */
enum { cui_ptr_size = 8 };
static inline uint8_t cui_rd8(uint64_t a) { return *(const uint8_t *)(uintptr_t)a; }
static inline uint16_t cui_rd16(uint64_t a) { uint16_t v; memcpy(&v, (const void *)(uintptr_t)a, 2); return v; }
static inline int32_t cui_rd32(uint64_t a) { int32_t v; memcpy(&v, (const void *)(uintptr_t)a, 4); return v; }
static inline float cui_rdf(uint64_t a) { float v; memcpy(&v, (const void *)(uintptr_t)a, 4); return v; }
static inline uint64_t cui_rd_ptr(uint64_t a) { uint64_t v; memcpy(&v, (const void *)(uintptr_t)a, 8); return v; }
static inline void cui_wr8(uint64_t a, uint8_t v) { *(uint8_t *)(uintptr_t)a = v; }
static inline void cui_wr32(uint64_t a, int32_t v) { memcpy((void *)(uintptr_t)a, &v, 4); }
static inline void cui_wrf(uint64_t a, float v) { memcpy((void *)(uintptr_t)a, &v, 4); }
static inline void cui_wr_ptr(uint64_t a, uint64_t v) { memcpy((void *)(uintptr_t)a, &v, 8); }
static inline void *cui_hptr(uint64_t a) { return (void *)(uintptr_t)a; }          /* host view of a guest range (in-place int / float arrays) */
static inline const char *cui_cstr(uint64_t a) { return (const char *)(uintptr_t)a; }

/* ---- hook-side machinery of ctrlui_hooks.c (step La; 1.2.0 only until the 1.1.3 side exists, step Lb)
 * registers: cui_hook_arg/set_arg = argument registers 0..7 (x0..x7), cui_hook_reg/set_reg = callee-saved / scratch registers (x8..x28), lr, sp;
 * cui_hook_argf/set_argf(c, n) = the n-th float argument (1.2.0: vreg n lane 0; 1.1.3 soft-float: the int bits of an argument register, Lb);
 * cui_regs_save/restore = copy of x0..x(n-1) around a nested call, cui_hook_call_orig = run the hooked guest function itself (indirect),
 * cui_hook_invoke = call a hook-called guest function (CUI_HF_*) with the registers as set, cui_site = a return-address site (CUI_SITE_*). */
static inline uint64_t cui_hook_reg(cui_hook_t c, int i) { return c->x[i]; }
static inline void cui_hook_set_reg(cui_hook_t c, int i, uint64_t v) { c->x[i] = v; }
static inline void cui_hook_set_lr(cui_hook_t c, uint64_t v) { c->x[30] = v; }
static inline float cui_hook_argf(cui_hook_t c, int i) { return c->v[i].f[0]; }
static inline void cui_hook_set_argf(cui_hook_t c, int i, float v) { c->v[i].f[0] = v; }
static inline uint64_t cui_hook_sp(cui_hook_t c) { return c->sp; }
static inline void cui_hook_set_sp(cui_hook_t c, uint64_t v) { c->sp = v; }
static inline void cui_regs_save(cui_hook_t c, uint64_t *sv, int n) { memcpy(sv, c->x, (size_t)n * sizeof sv[0]); }
static inline void cui_regs_restore(cui_hook_t c, const uint64_t *sv, int n) { memcpy(c->x, sv, (size_t)n * sizeof sv[0]); }
static inline void cui_hook_call_orig(cui_hook_t c, uint64_t off) { call_indirect(c, IMG(off)); }
enum { CUI_SITE_TARGET_INIT, CUI_SITE_LIST_ROW, CUI_SITE_ENEMY_WIN, CUI_SITE_LIST_DRAW, CUI_SITE_SLIDER_SEG, CUI_SITE_SAVE_ROW, CUI_SITE_COUNT };
static const uint32_t cui_site120[CUI_SITE_COUNT] = { 0x3971e8, 0x3f4d6c, 0x38555c, 0x3f4980, 0x418c3c, 0x3ece8c };
static inline uint64_t cui_site(int id) { return IMG(cui_site120[id]); }
enum { CUI_HF_NEW, CUI_HF_BUTTON_CTOR, CUI_HF_ADD_ITEM, CUI_HF_FILL_RECT, CUI_HF_DRAW_ENEMY_PARAM, CUI_HF_RESET_SCISSOR, CUI_HF_DRAW_WINDOW, CUI_HF_ADD_WIDGET, CUI_HF_SET_BTL_CMD, CUI_HF_INIT_TARGET };
void f_432f80(ctx_t *c);  /* operator new(w0) */
void f_3abf0c(ctx_t *c);  /* JobsMenuButton::JobsMenuButton(this, w1, w2 id, w3 icon, x4 text, x w5, y w6, w w7, h [sp]) */
void f_413988(ctx_t *c);  /* JobsMenu::AddItem(menu, item) */
void f_372d44(ctx_t *c);  /* MtxGraphics3D::FillRect (gradient) */
void f_388654(ctx_t *c);  /* BattleClass::DrawEnemyParamWindow(battle, gfx) */
void f_3710cc(ctx_t *c);  /* MtxGraphics3D::ResetScissor(gfx) */
void f_3e1998(ctx_t *c);  /* GameClass::DrawWindow(gc, gfx, x, y, w, h, alpha) */
void f_411644(ctx_t *c);  /* MenuClass::AddWidget(menu, id, x, y, w, h, type) */
void f_393e9c(ctx_t *c);  /* BattleClass::SetBtlPlayerCommand(battle) */
void f_396ee4(ctx_t *c);  /* BattleClass::InitTargetCursor(battle, w1 group) */
static inline void cui_hook_invoke(cui_hook_t c, int hf) {
    switch (hf) {
    case CUI_HF_NEW: f_432f80(c); break;
    case CUI_HF_BUTTON_CTOR: f_3abf0c(c); break;
    case CUI_HF_ADD_ITEM: f_413988(c); break;
    case CUI_HF_FILL_RECT: f_372d44(c); break;
    case CUI_HF_DRAW_ENEMY_PARAM: f_388654(c); break;
    case CUI_HF_RESET_SCISSOR: f_3710cc(c); break;
    case CUI_HF_DRAW_WINDOW: f_3e1998(c); break;
    case CUI_HF_ADD_WIDGET: f_411644(c); break;
    case CUI_HF_SET_BTL_CMD: f_393e9c(c); break;
    case CUI_HF_INIT_TARGET: f_396ee4(c); break;
    }
}
/* engine matrix stack / window metrics (enhance.c, gl1.c): op 0 push, 1 translate x, 2 pop */
void rt_gfx_matrix(ctx_t *c, uint64_t gfx, int op, float tx);
void rt_gfx_translate(ctx_t *c, uint64_t gfx, float tx, float ty);
void rt_gfx_scale(ctx_t *c, uint64_t gfx, float sx, float sy);
void gl1_window_size(int *w, int *h);
static inline void cui_gfx_matrix(cui_hook_t c, uint64_t gfx, int op, float tx) { rt_gfx_matrix(c, gfx, op, tx); }
static inline void cui_gfx_translate(cui_hook_t c, uint64_t gfx, float tx, float ty) { rt_gfx_translate(c, gfx, tx, ty); }
static inline void cui_gfx_scale(cui_hook_t c, uint64_t gfx, float sx, float sy) { rt_gfx_scale(c, gfx, sx, sy); }
static inline void cui_window_size(int *w, int *h) { gl1_window_size(w, h); }
static inline int cui_ws_dx(void) { return rt_ws_dx(); }
static inline int cui_ws_full_dx(void) { return rt_ws_full_dx(); }  /* to the picture's real edge (cui_ws_dx: a menu's margin, at most 16:9) */
int rt_ws_bdy(void);  /* enhance.c: how much lower the battle windows sit (order B's dy - the touch panel's lift) */
int rt_bui_lower(void);  /* enhance.c: F1 "Battle window position: Lower", fixed at battle start */
int rt_bui_large(void);  /* enhance.c: F1 "Battle window size: Large" in effect now (a battle, pixel scaling): the battle UI in the fit box */
float rt_bui_large_f(void);  /* ... and that box's scale against the fit box (its margin, wsaxis.h ws_large_f); 0 = not in effect */
static inline int cui_ws_dy(void) { return rt_ws_bdy(); }  /* order B: the battle UI sits dy lower (flush with the bottom edge); + the Pixel-mode push */

#endif

/* touch injection (the host's game_touch entry; set by the window host) and the canvas size in pixels */
static inline int cui_touch_ok(void) { return padui_touch != NULL; }
extern int g_padui_own_press;  /* padui.c: the last press the game got was one of these, not the player's (padui_pointer clears it) */
static inline void cui_touch(int action, float x, float y) { if (action == 0) g_padui_own_press = 1; padui_touch(action, x, y); }
extern int cui_sw, cui_sh;  /* padui_surface() */
static inline int cui_surface_w(void) { return cui_sw; }
static inline int cui_surface_h(void) { return cui_sh; }
#endif
