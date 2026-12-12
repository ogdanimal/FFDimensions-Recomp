# 1.1.3 look step: 1.2.0 controller-UI hook sites to map (request for B)

The 1.2.0 controller-mode look lives in `src/runtime/ctrlui_hooks.c` (since 1a04dfe engine-neutral through `cui_eng.h`). Each site
below is a 1.2.0 address the generator hooks (function entry = `rt_ctrlui`, mid-function = `rt_ctrlui_pre`, run before the
instruction at that address). For the 1.1.3 port each needs: the 1.1.3 address (Thumb), the instruction there, and the 1.1.3
register / stack slot for every 1.2.0 register the case reads or writes (read the case in ctrlui_hooks.c: `cui_hook_reg(c, N)`,
`cui_hook_arg`, `cui_hook_argf`, stack slots `sp+...`). Struct ids the cases use and that are `CUI_UNK` on 1.1.3 are listed in
`cui_eng.h` (BATTLE 6E38/6E50/6E58/6E60/7C4C, FIELD FBE0/FBE8/FBF0, GAME 172F8, ITEM B4/B9/D8/DC, MENU 38/44/2B4, WHO_8,
SHOPBG_640/648, CAP_8). Already known on 1.1.3: the list hand site 0xd062a (B49), InitMenuItemCtrl config rows (B48, used in c1),
MenuWidget::Update 0xe90ed, MoveMessageSelect after-Update 0xaee8f, MainDraw hand 0xbc0b7.

Order = the order M ports them (Lb1 first).

## Lb1: frameless rows, hands, save list (YES_NO / save rows / menus)
- Entry hooks (`rt_ctrlui`): 0x4138e4 MenuWidget::Draw; 0x3ac178 JobsMenuButton::Draw; 0x3ae7fc JobsMenuMemberInfoItem::Draw;
  0x40f06c MenuClass::DrawLR; 0x40fcc0 DrawPlayerIconList; 0x419458 JobsMenuSlidePad::Draw.
- Frameless rows (x = -2000): 0x40c51c, 0x40bb5c, 0x40d208, 0x40d7f0, 0x40dda0, 0x40e6ac, 0x405c4c, 0x405cb0, 0x408164,
  0x408238, 0x408874, 0x409354, 0x3ae07c, 0x4103e0, 0x4105a8, 0x40c268, 0x40c2f8, 0x40c1b4, 0x40c1cc, 0x40c390, 0x3f4c08,
  0x3f4d6c, 0x3ac854, 0x3ae9f0, 0x417278.
- DrawMainMenu frame + hand: 0x40a0bc, 0x40a428, 0x40a6c8. Member pick / misc rows: 0x3ae8b4, 0x409f54, 0x40ecb4, 0x40ef58,
  0x40d36c, 0x40b640, 0x40b6d0. DrawWidget zone table: 0x40619c, 0x406100, 0x406134, 0x405f7c, 0x406000.
- List rows: 0x3f4f8c (JobsMenuListControl::Draw after rows; 1.1.3 hand part known), return sites 0x3f4d6c / 0x3f4980.
- Save list (compact 6 rows): 0x3ecd50, 0x3ecdb8, 0x3ece20, 0x3ece88, 0x3ece8c, 0x3ecec0, 0x3eebb0, 0x3eec5c (B48: 1.1.3
  UpdateSaveSceneMode AddWidget rows = one loop call at 0xcaaa8 (rows 5/6 at 0xcaabe), DrawSaveSlot one hook at 0xcbf20, r5 = pitch).
- Back from sub-pages: 0x402c58, 0x3fd7e4, 0x3fdd6c, 0x400458. DrawScrollBar: 0x3ea424, 0x3ea494, 0x3ea50c.

## Lb2: shops
- DrawShopBg: 0x4081c4 / 0x4082a8 (w28 = 0), 0x4081c0 / 0x4082a4 (Buy/Sell label centring, SHOPBG +0x640/+0x648), 0x407d88 (tab hand).

## Lb3: config
- Sliders: 0x418c38 (segments; return site 0x418c3c), 0x418c74, 0x418ca8. Page 0 rows: 0x3f84e0, 0x3f876c, 0x3f8538, 0x3f8584,
  0x3f8824 (B47 OPEN rows 4/5; c1 used B48's 0xd2e80 / 0xd2ece / 0xd2f1e / 0xd3338 / 0xd33ac for the row drop + minimap move).

## Lb4: battle (docked band, hidden pills, shifted battlefield)
- Entry hooks: 0x37ba38, 0x3776b8, 0x386f3c, 0x3f3a04, 0x397850 (battlefield draws shifted by a translate).
- Unconditional: 0x388648, 0x387bbc (DrawPlayerParamWindow epilogues), 0x385278 / 0x38527c (around DrawBtlBg), 0x3886a0, 0x3880c4.
- Band: 0x387f48, 0x38778c, 0x3877dc, 0x387898, 0x387ffc, 0x38869c, 0x388700, 0x388724, 0x394034, 0x3940c4, 0x38555c (return site
  ENEMY_WIN), 0x3f50b8, 0x3f5118, gauges 0x388368, 0x3884e4, 0x388520, 0x3885bc, 0x388614, target init 0x3971e8 (return site),
  0x37f984 (SetTouchRect).
- Select apply 0x3c5854 (1.1.3 MoveMessageSelect after-Update 0xaee8f known), MainDraw hand 0x3d8c70 (1.1.3 0xbc0b7 known).

## Lb5: title + name entry
- 0x3dbe7c (cloud icon), 0x3dbd20 ("TOUCH TO START"), 0x40a310 (tap hint) - B47 rows 1-3 say these are ABSENT in 1.1.3: confirm
  nothing else needs hiding on the 1.1.3 title in controller mode. 0x401d8c (name input auto tick; B48: createEditText(String, 6),
  isEditTextExec poll, getEditText).
