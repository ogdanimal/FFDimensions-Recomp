# 1.1.3 widescreen: port plan (Worker M, 2026-12-09, no code yet)

Inputs: `src/runtime/enhance.c` (1.2.0 widescreen: 22 entry hooks in `rt_enhance`, 32 pre-instruction points in `rt_enhance_pre`, plus the
layout / anchor machinery), `docs/decomp/WIDESCREEN.md`, `docs/V113-PROTO.md` (hook shapes), `v113-hookmap.tsv`, `V113-OFFSETS.md`,
`V113-OPEN-ROWS.md`. Mid-function rows were re-derived by disassembling `libjniproxy.so` (1.1.3); `?` rows are NOT resolved here (B47 owns them).

Legend. Confidence: V / I from the TSV; "D" = re-derived from 1.1.3 disassembly in this pass (strong); UNVERIFIED = a guess to check with an observe hook
before use. Hook shapes (V113-PROTO P1-P3): **O** observe (no register change), **C** call-continue (may change regs / call guest, then the original
instruction is stepped), **R** call-return (replace: set r0, PC = LR). "this" is r0 for member functions.

## 0. Calling convention differences that apply to every row

- Soft-float: every float is a 32-bit int in r0-r3 / stack. A 1.2.0 edit of `c->v[k].f[0]` becomes an edit of the int register or stack word holding the
  IEEE bits (host does `f32 <-> u32`). Float returns come back in r0.
- Member functions: r0 = this, then args. `FillRect(gfx,x,y,w,h)`: r0 gfx, r1 x, r2 y, r3 w, [sp] h (at entry). The 8-arg FillRect: gfx,x,y,w in
  r0-r3, then h, c0, c1, c2, c3 all on the stack ([sp]..[sp+16]); 1.2.0 had c0..c2 in x5..x7 and c3 on the stack, so the corner-colour juggling changes.
- Returning `vector2` (touch positions): AAPCS hidden pointer, the buffer is an `sp`-relative slot of the caller (see world map rows). Float x is the first word.
- 32-bit pointers: every pointer field is 4 bytes, so most struct offsets shift by -4 per preceding pointer (the TSV `struct_off` rows apply that rule).
- Guest calls from a hook with more than 4 args need stack args (DrawImageEx has 11, FillRect8 has 9); `g32_call` must support them (check; the save hook
  already does a nested guest call).
- Re-entry: the 1.2.0 `call_body` pattern (run the hooked function's own body from inside its hook, guarded by an `in_*` flag) works in 1.1.3: the nested
  call hits the same hook, which returns CONTINUE because the flag is set. Cost is one halt + one step per call; fine for per-frame / per-window hooks, and
  acceptable (<= 0.25 us per call, PROTO P3) for FillRect / DrawWindow (tens per frame).
- Globals: `game_class()` = `rd32(rd32(0x28c808 + 0x10000000))` (g_myApplet, V; the object is at guest 0x20003018). FieldClass = GC+0x32c08, BattleClass = GC+0x40518,
  MenuClass = GC+0x3204c (P1 and OFFSETS). Base is `this` for every hooked member function anyway.

## 1. Non-hook parts

| Part | 1.2.0 | 1.1.3 plan |
|---|---|---|
| Setting -> W | `rt_widescreen_set(aspect)` from `settings.c`; `g_enh_on`; `ws_width()` = 384 * aspect rounded to even, clamp 640..1536 | host code only (shared); the 1.1.3 launcher calls it from the same settings. Hooks run only while `g_enh_on` (1.1.3 `g32_hook_*` table entries can be installed once and made no-ops when off, or installed on enable: `InvalidateCacheRange`). |
| Frame start | `rt_enhance_frame_begin()` before each `render()`: `gl1_window_size`, W, `g_ws_frame`, `g_ws_fx` (exact 384 x aspect), `gl1_set_canvas(g_ws_fx/640)`, `layout_sync(dx)` | same host function called before `g32_call(render)` in the proto hosts (`main_proto.c`, `main_win.c`); no guest dependency except `layout_sync`. |
| Canvas | gl1 (`g_canvas`): the game keeps its own 4:3 letterbox viewport, touch numbers and scissors; gl1 clips game draws to the viewport widened by the factor (`gl1_set_canvas`), only for draws made under the game's letterbox ("in_box"). No JNI `sizeChange` change, no projection override. | gl1 is already linked into 1.1.3 and shared, nothing to port. Requirement: 1.1.3 `MainScene::Paint` must use the same letterbox (it does: it calls `MainScene::SetViewPort` then `Set2DModeMatrix(640,384)`, seen in the disassembly). `sizeChange` is called with the window size exactly as for 1.2.0. |
| Field pass | `gl1_set_wide(W/640)` around `DrawMapField`; `FieldClass+0xc` (view width) written W | row 3b0328 / 3beb1c below; `FieldClass+0xc` is the view width in 1.1.3 too (D: `SetTriggerKeyPush` divides by `*(this+0xc)`). |
| Pillar art | `SetFixViewPort` hook drops `gl1_drop_game_draws(1)` before the border art | **Not needed in 1.1.3**: `MainScene::Paint` (0xd1f04) does not call `SetFixViewPort` and draws no border art (PROTO already notes this). Skip the row, but check `SetFixViewPort` (0x71c79) has no other caller with draws after it. |
| Tile batch capacity | after `SceneDraw`, `DrawMapField` re-inits the 8 `MtxPrimitive` batches to 0x3330 vertices (offsets FieldClass+0xdbb0 = row 60, MtxPrimitive+0x48 = row 25) | **Replace by one call hook on `MtxPrimitive::Init` (0x76f24, V, entry r0 this, r1, r2, r3 = capacity)**: when `g_enh_on` and r3 == 0xccc, set r3 = 0x3330. D: `FieldSceneInit` passes exactly 0xccc in r3 (two call sites at 0xa0a7e, 0xa0a92) and `Init` stores r3 at +0x30. No struct offsets needed, rows 25 and 60 are avoided. Only batches built after the setting is on are enlarged (change = next map load; acceptable, or raise always). |
| `SceneDraw` render-target size | `rd32(*(gfx+8))` width / height | use `gl1_window_size` directly (same value for the on-screen pass); avoids the MtxGraphics3D layout. |
| Layout table patching (`g_lay`, `layout_apply`, anchors) | pointer at `GameClass+0x4de60` -> big-endian records of 14 bytes, x = BE s16 at rec+5 (hi at +5, lo at +6) | **Record layout is the same in 1.1.3 (D: `DrawLayoutData` reads x from record bytes 5/6, y from 7/8, as 1.2.0)**. Blocked on the table pointer (`GameClass+0x4de60`, OPEN row 66) and on the 1.2.0 record ids (0x33..0x3c, 0x43, 0x45, 0x46, 0x93, 0x24..0x31, 0x2a, 0x1..0x15) being the same in 1.1.3's `layout.dat` (**UNVERIFIED: a data check, compare the records of the OBB layout.dat: x, y, w, h per id**). |
| Anchored items / widget table | `anchor_item` (AddItem), `widget_note` (AddWidget): re-anchor on window resize | host logic, shared; needs the item float offsets (1.2.0 +0x28/2c/30/34 = 1.1.3 +0x1c/0x20/0x24/0x28; V/I/V/V) and the item vtable word / id word (UNVERIFIED: vtable at +0, id 1.2.0 +8 -> 1.1.3 +4). |
| Controller UI parts mixed into the same file | `cmd_*`, `layout_ctrl`, `layout_save`, `layout_cfgbody`, `layout_name`, `member_scope`, `pl_*`, `ctrlui_active()` | **Out of scope for the widescreen port.** In 1.1.3 call `layout_sync` with those branches off (`ctrlui_active()` = 0) so only `layout_apply`, `anchor_resync`, `widget_resync` run. |

## 2. Hook table (1.2.0 addresses are image offsets; 1.1.3 addresses are vaddr, Thumb bit not shown)

Entry hooks (22), `rt_enhance`. Entry args in 1.1.3: r0 = this, r1.. (soft-float), stack from [sp].

| # | 1.2.0 | Function | Widescreen role | 1.2.0 hook / regs | 1.1.3 addr (conf) | 1.1.3 shape and registers | Offsets / globals (status) |
|---|---|---|---|---|---|---|---|
| E1 | 0x3b0328 | FieldClass::SceneDraw(field,gfx) | the field opts in: `g_ws_frame = ws_width(dst dims)` | entry, returns 0 (continue); reads x0 field, x1 gfx, `gfx+8 -> dims` | 0xa10b0 (V) | C, r0 field, r1 gfx; only writes the host global `g_ws_frame`. Use `gl1_window_size` instead of the `gfx+8` dims. | none needed (log-only +0xdc10 -> 0xbf00 I, +0xaf0 -> 0xa5c I) |
| E2 | 0x3beb1c | FieldClass::DrawMapField(field,gfx,zoom) | raise tile batches, write view width, `gl1_set_wide`, run body nested, restore | entry, nested `call_body`; x0 field | 0xa9ffc (V) | C with `in_mapfield` guard: r0 field, r1 gfx, r2 zoom bits. Write `*(r0+0xc) = (float)W` (D), `gl1_set_wide(W/640)`, nested guest call of the body with saved r0-r3, restore. The tile batch part is replaced by the `MtxPrimitive::Init` hook (section 1). | `FieldClass+0xc` view width: D (row 13 shares it, B47 may confirm); `+0xdbb0` row 60 avoided |
| E3 | 0x372c4c | MtxGraphics3D::FillRect(gfx,x,y,w,h) | edge rule: x <= 0 reaches -dx, x+w >= 640 reaches 640+dx | entry, nested; edits x1 (x), x3 (w) | 0x7387c (V) | C with `in_fill` guard: r1 = x, r3 = w (same registers, ints). Cond: not `g_in_money/g_band_nobleed/g_raw_fill`, `g_wide_now <= 1`. | none |
| E4 | 0x372d44 | FillRect(gfx,x,y,w,h,c0..c3) | same edge rule; 4-colour gradient keeps rect, flat side strips of the edge colours | entry; reads x0..x7 + 8th on stack; rewrites x1,x3,x5..x7 and the stack colour | 0x73944 (V) | C with `in_fill8`: r1 = x, r3 = w. **Differs**: c0..c3 are at [sp+4], [sp+8], [sp+12], [sp+16] and h at [sp]; the side-strip calls rewrite the stack words, and the host's own flat-fill call (`fill_flat`) needs a 9-word call (4 regs + 5 stack). | none |
| E5 | 0x403140 | MenuClass::MoveSlide | page slide runs to N = 160*ceil((640+dx)/160) | replaces body when state (+0xbd0) == 3 | 0xdc5d8 (V) | R or C: r0 menu; fields +0xbd0 state, +0xbd4 offset, +0xbd8 dir. | +0xbd0/bd4/bd8 -> +0xb3c/b40/b44 (I, B45) |
| E6 | 0x386d64 | BattleClass::DrawBtlBg | mirrored copies beside the picture | replaces the whole function: GetTexture(0xc), tex+0x38/+0x3c w/h, BattleClass+0xe4/e8/ec shake, +0x6de8/+0x6df0 zoom state / counter, 3 x DrawImageEx | 0x80e54 (V) | **Change of method (recommended)**: D shows the 1.1.3 body has the same shape (zoom 0x63c4 / 0x63cc, 640/384 centring, GetTexture, **one** `DrawImageEx` call at 0x80fcc). Hook the **DrawImageEx call at 0x80fcc** instead (C): r0 gfx, r1 tex, r2 x0, r3 y0 (float bits), [sp] W, [sp+4] H, [sp+8] u, [sp+12] v, [sp+16] uw, [sp+20] vh, [sp+24] flag, [sp+28] col, [sp+32] mode; draw the left / right copies with x0 -/+ W, flag 1 (mirror), u/uw inset by half a texel, then let the original (inset too) run. This removes the need for texture w/h (rows 21, 22), the shake (rows 36-38) and the zoom offsets. UNVERIFIED: the original's u/uw args equal (0, iw) and the call is reached only in the normal branch. Owner choice: mirrored sides. | none (zoom 0x63c4/0x63cc I not needed with the call-site hook) |
| E6y | 0x386d64 | same (order B, 12-10/11) | top / bottom margins per FFD_BTLBG_Y (zoom default, owner 12-11; off / mirror / bottom test switches, NOTES DrawBtlBg), shared wsaxis.h ws_btlbg_quads | 1.2.0 hook draws them | 0x80fcc (V, 12-10) | hk_btlbg: y0 = r3, H = [sp+4], v [sp+0xc], vh [sp+0x14]; copies by g32_call(DrawImageEx) before the original quad, zoom rewrites r2 / r3 / [sp] / [sp+4]; gradient by FillRect 0x73945; GL name tex+4 for gl1_tex_top_avg. Shots at 1024x768: all three modes as 1.2.0 | C | - |
| E7 | 0x384fd8 | BattleClass::BattleSceneDraw | sets `g_in_battle` | nested body | 0x7f8e8 (V) | C with `in_bsd`: nested call with r0 saved. | none |
| E8 | 0x3e1998 | GameClass::DrawWindow(gfx,x,y,w,h,a) | battle windows touching an edge bleed by dx | edits x2 = x, x4 = w | 0xc2c10 (V) | C: r0 this, r1 gfx, r2 = x, r3 = y, **[sp] = w**, [sp+4] = h, [sp+8] = a (D from `DrawMoneyWindow`'s call). Edit r2 and the stack word w. Only while `g_in_battle`. | none |
| E9 | 0x41b244 | SpriteClass::BoxFSet(x,y,w,h,..) | same edge rule (transition bars, error box) | edits x1, x3 | 0xef634 (V) | C: r1 = x, r3 = w (assumes r0 = this: UNVERIFIED, check arg order). | none |
| E10 | 0x382470 | BattleClass::BattleSceneInit | `g_pane_add++` around the body (the bottom-right pane widgets) | nested | 0x7de68 (V) | C with `in_binit`. | none |
| E11 | 0x393e9c | BattleClass::SetBtlPlayerCommand | same, party command list | nested | 0x8bd48 (V) | C with `in_bcmd`. | none |
| E12 | 0x413988 | MenuWidget::AddItem(widget,item) | items built in a group (`g_pane_add / g_grp_add / g_field_add`) are moved by +dx; the full-screen slide pad is widened to [-dx, 640+dx]; anchored for later resize | entry, reads x1 item, `rd64(item)` vtable, floats +0x28/2c/30/34, id +8; ctrlui `pl_note` needs the return address | 0xe9438 (V) | C: r0 widget, r1 item. Floats at +0x1c (x, V), +0x20 (y, I), +0x24 (w, V), +0x28 (h, V): read and write float bits. Skip the `pl_note` (controller UI). | item float offsets V/I/V/V; vtable +0 and id word +4 UNVERIFIED |
| E13 | 0x3fa330 | MenuClass::SetWorldMapParam | `g_grp_add++` | nested | 0xd43e0 (V) | C with `in_world`. | none |
| E14 | 0x411810 | MenuClass::CreateWorldMapPlaceList | `g_grp_add++` | nested | 0xe7cd8 (V) | C with `in_wplace`. | none |
| E15 | 0x409e80 | MenuClass::DrawMainMenu | patch layout ids 0x24..0x31 only inside | nested + `layout_scope` | 0xe1bcc (V) | C with `in_dmm`; needs row 66. | `GameClass+0x4de60` row 66 (blocker) |
| E16 | 0x3ef3f0 | GameClass::DrawMemberInfo | `member_scope` (controller UI only) | nested | 0xcc554 (V) | **skip** (only acts when the controller layout is on). | n/a |
| E17 | 0x3f7c84 | MenuClass::InitMenuItemCtrl | same layout scope | nested | 0xd2a64 (V) | C with `in_imic`; needs row 66. | row 66 (blocker) |
| E18 | 0x3af8e4 | FieldClass::FieldSceneInit | `g_field_add++`: field menu buttons (right edge 636) and the full-screen slide pad | nested | 0xa08c4 (V) | C with `in_finit`. | none |
| E19 | 0x3ca910 | FieldClass::DrawMoneyWindow | `g_in_money` (no FillRect edge rule), money window moved -dx by two pre points | nested | 0xb2378 (V) | C with `in_mw`. | none |
| E20 | 0x3caf38 | FieldClass::DrawMiniMap(gfx) | one translate: -dx (left) or +dx (right, `g_FiledMiniMapPosition != 0`) around the body | nested; x1 gfx; reads `*IMG(0x45cb58)` | 0xb27ac (V) | C with `in_mm`: r1 = gfx; PushMatrix 0x725a1 / Translate 0x72679 (gfx, x, y, z as float bits in r1..r3) / PopMatrix 0x725dd. Position value: `g_FiledMiniMapPosition` is the symbol at vaddr 0x28c0dc (TSV V); read the **int at that address directly** (1.2.0 reads through a GOT slot pointer). | symbol 0x28c0dc (V) |
| E21 | 0x37f984 | MtxTouchPanel::SetTouchRect(x,y,w,h,prio) | battle's literal touch rects widened / moved | edits v0 (x), v2 (w) | 0x7be7e (V) | C: r0 panel, r1 x, r2 y, r3 w, [sp] h, [sp+4] prio. Literals (498, 142, 110) exist in the same 1.1.3 battle functions (D: `SelectTargetExec`, `SetBtlPlayerCommand`, `BattleMenuMain`, `InitTargetCursor`), so the match table carries over. | none |
| E21y | 0x37f984 | same (order B, 12-10) | the same rects reach the top / bottom margins under the taller canvas: y = 0 rects -> y -dy, h + 2dy; (0,38,498,346) -> h + dy (the top message band stays out); (498,274,142,110) -> h + dy | edits v1 (y), v3 (h) | 0x7be7e (V, 12-10) | r2 = y; h is the caller's stack word [sp] (gst32 before the body reads it). Run 12-10 at 1024x768 (dy 48): 1.1.3 logs (0,0,640,384) -> (0,-48,640,480); 1.2.0 GetHitStartTouchRectID hits for taps at y -19 and 406 (id 10000) | C | - |
| E22 | 0x370d70 | MtxGraphics3D::SetFixViewPort | drop pillar art | `gl1_drop_game_draws(1)` | 0x71c78 (V) | **N/A** in 1.1.3 (no border art, Paint does not call it). | none |

Pre-instruction / patch points (32), `rt_enhance_pre`. "1.2.0 reg" is what the 1.2.0 hook edits.

| # | 1.2.0 | Function | Role | 1.2.0 reg | 1.1.3 addr (conf) | 1.1.3 instruction and WHERE the value is | Shape | Offsets (status) |
|---|---|---|---|---|---|---|---|---|
| P1 | 0x419368 | JobsMenuSlidePad::Update +0xf0 | centre clamp literal 658 = item w + 18 | x8 = literal | 0xedf34 (V) | `ldr r0, [pc, #0xdc]` loads 658.0 (0x44248000, D) into **r0**; the next instruction `ldr r1, [sp, #8]` then `fsub`. Hook at 0xedf36 (the instruction after the load): `r0 = f32(item_w) + 18.0` where `item_w` = float at `r4 + 0x24` (r4 = this, set at entry, D). | C | item w +0x30 -> +0x24 (V) |
| P2 | 0x3c2974 | FieldClass::SetTriggerKeyPush +0x2a4 | card hit test: fdiv by W becomes divide by 1 | s1 = W | 0xacf2e (I) | `bl __aeabi_fdiv` with **r1 = W** (just loaded: `ldr r1, [r1]` from `this+0xc`, D) and r0 = i2f(trunc(W/2 + x)). Hook before the bl: if W > 640.5: `card_dx = (W-640)/2`, `r1 = 0x3f800000`. | C | `FieldClass+0xc` D |
| P3 | 0x3c297c | same +0x2ac | subtract card_dx; second divisor 1 | s0 -= dx; s1 = 1.0 | 0xacf34 (I) | `ldr r1, [pc]` = 640.0 (D, at 0xacf32), then `bl __aeabi_fmul` with **r0 = the quotient**. Hook at the bl: `r0 = f32(r0) - card_dx`, `r1 = 0x3f800000`. | C | none |
| P3y | 0x3c29bc | same +0x2ec (order B) | card hit test y under the taller field pass: cardY = trunc(H/2 + y) - (H - 384) / 2 - 26 | s0 = (s0 * H - (H - 384) / 2) / 384 when H > 384 | 0xacf88 (V, 12-10) | `bl __aeabi_fdiv` with **r0 = trunc(H/2 + y)** (float) and **r1 = H** (r6, from `this+0x10`); then fmul 384.0, fadd -26.0. Hook before: if H > 384: r0 -= (H - 384) / 2, r1 = 384.0 | C | `FieldClass+0x10` D |
| P4 | 0x3e8334 | GameClass::DrawLayoutData +0x94 | sign-extend the record x (u16 from two ldrb) | x15 | 0xc74c8 (V) | `adds r5, r4, r0`: **r4 = x** (D: `r4 = (byte5 << 8) | byte6`). Hook before: `if (r4 & 0xffff) >= 0x8000: r4 = (int16)r4`. Per record draw (tens/frame): C is OK, or avoid the hook by writing the patched record already sign-handled. Only needed when a patched x < 0 (the Use button at 0x93). | C | none |
| P5 | 0x39b4b8 | BattleClass::SetBtlEnemyParam +0x30c | compute the enemy shift `en_s` from the formation | x20 = BattleClass; only reads formation rows, +0x7de8, writes `en_s` | 0x917ac (I) | after the base x/y are stored (D: x at [r4+0x5ec], y at [r4+0x5f0], r4 = BTLACT = arg r1). **BattleClass this = word at [sp+0x24]** (D, stored at 0x91766; frame fixed). The 1.2.0 hook reads no argument (only logs). Observe-style, but writes a host global: C. | C | formation count +0x6cec -> **+0x6304 (D, InitBtlEnemyParam)**; rows +0x6cf0 -> **+0x6308 (D)**, stride 16, id +0, x +4, y +8, flags +12 (D: loaded +0x6308 / +0x630c / +0x6310 / +0x6314); back-attack flags +0x7de8 -> +0x7390 (I; D: InitBtl adds 0x7390 and tests `#6`) |
| P6 | 0x383fe8 | BattleClass::InitBtl +0x1bc | after InitBtlStatus: shift the enemy base x by en_s | x19 = BattleClass | 0x7ecb6 (V) | the instruction after `bl InitBtlStatus`; **this = r6** (D: `adds r0, r6, r1` with r1 = 0x7390) (also r4 and [sp+0x14]). | C | BTLACT array: 1.2.0 `+0x1a8 + i*0x840`, flag `+0x14 == 1` (enemy), base x `+0x63c`. 1.1.3: base x **+0x5ec (D)**; enemy flag **+0x10 (D: SetBtlEnemyParam stores 1 there)**, 1.2.0 +0x14 is OPEN row 17 (needs B47 confirm); array base (1.2.0 0x1a8 -> 1.1.3 0x180, I) and stride (**0x780 from InitBtlEnemyParam's `0xf << 7`**, vs 0x840) UNVERIFIED: InitBtlEnemyParam walks from this+0x8a04 which is not 0x180 + k*0x780, so resolve the array by an observe hook on 0x7ecb6 before use. |
| P7 | 0x38e518 | BattleScriptExec +0x202c (op 0x50 mode 3) | script move of an enemy: x -= en_s | w23 = x int, x22 = BTLACT | 0x87300 (I) | at 0x87300 **r0 = x (int)** (`ldr r0, [sp, #0xc4]` at 0x872fe; D); the next call is `i2f(r0)` at 0x87304 and then MovePos. BTLACT = **r6** (UNVERIFIED at this point; D: `[r6, #0x10] == 1` is tested after MovePos at 0x87348 and the base store `[r6+0x5ec]` follows, so r6 is the actor). Hook: `if rd32(r6+0x10) == 1: r0 -= en_s`. | C | enemy flag +0x10 (D, row 17) |
| P8 | 0x38c790 | BattleScriptExec +0x2a4 (op 0x53 mode 2) | enemy base x -= en_s | w22 = x, x24 = BTLACT | 0x864d8 (I) | `ldr r1, [sp, #0xec]` (x) then `str r1, [r5, #0x5ec]` (0x864da; D); **r5 = BTLACT** (`push {r1}; pop {r5}` at 0x864a0). Stack-slot patch: before 0x864d8, `if rd32(r5+0x10)==1: wr32(sp+0xec, rd32(sp+0xec) - en_s)`. [sp+0xec] is reused later for another purpose, but on this path the next uses are the store itself. | C | enemy flag +0x10 |
| P9 | 0x397934 | BattleClass::DrawTargetCursor +0xe4 | left clamp 6 -> 6 - en_s | x0 | 0x8eecc (V) | `movs r0, #6` immediately before `bl MATH_MAX(r0, r1)`: **hook at the bl: r0 = 6 - en_s**. | C | none |
| P10 | 0x406624 | MenuClass::AddWidget(id,flags) +0xac | the widget x stored into the table is moved for edge-touching widgets (x <= 8 -> -dx; x+w >= 624 -> +dx); noted for resync | w19 flags, w20 id, w22 x, w24 w, x8 entry | 0xdee70 (I) | at `str r2, [r1, #4]`: **r2 = x** (D), **r1 = entry address** (so the x cell = r1 + 4), **r5 = id**, **w = [sp+4]**, **flags = [sp+0x10]** (read at 0xdee7c), h = r0. Hook: edit r2, call `widget_note(r1+4, x, side, new)`. The table itself: this+0x810, stride 0x18, 0x20 entries (D; B45's row said 0x8a4 -> 0x810: OPEN rows 43/44 effectively answered by this). | C | table +0x810 / stride 0x18 (D); `layout_id_patched` needs row 66 |
| P11 | 0x3ca79c | FieldClass::DrawTimer +0x1b4 | timer window x right-anchored (+dx) / slides | x21 = window x, x20 = timer struct (flags byte, counter at +8) | 0xb222c (V) | before `str r2, [sp, #0x20]`: **r1 = window x** (D: stored to [sp+8] two instructions later, y in r2 = +0xb7 path). The timer struct (`t`, flags + counter) is UNVERIFIED: **r5** is the FieldClass this (D: `str r0, [r5, #0x4a0]`), so t is a field of it; the offsets of `rd32(t)` and `rd32(t+8)` are in OPEN rows 14 / 16 (blocked). | C | blocked on rows 14/16 (t layout) |
| P12 | 0x3ca9f8 | DrawMoneyWindow +0xe8 | window x -dx | x2 = x | 0xb2422 (V) | the `bl DrawWindow` call: **r2 = x** (`movs r2, #0x28`, D): hook `r2 -= dx`. | C | none |
| P13 | 0x3caa40 | DrawMoneyWindow +0x130 | its text x -dx | x3 | 0xb2456 (V) | the `bl DrawString` call: **r3 = x** (D: r3 = `[sp+0x18] + 0x4c`; the third argument after gfx and the string); hook `r3 -= dx`. Position of the dx within the argument list is UNVERIFIED (could be the stack word [sp]); check with an observe hook that r3 equals the drawn x. | C | none |
| P14 | 0x384304 | BattleMain +0x1a0 | bottom-right panel x 586.0 closed -> +dx | s0 = float stored into item x | 0x7f00e (V) and 0x7f09c (V) | **two copies in 1.1.3**: 0x7f00e `str r0, [r4, #0x1c]` with **r0 = 586.0** (0x44128000, D) and 0x7f09c `str r3, [r1, #0x1c]` with **r3 = 586.0** (D). Hook both: `reg = f32(reg) + dx`. | C x2 | item x +0x1c (V) |
| P15 | 0x384840 | BattleMain +0x6dc | panel x 480.0 open -> +dx | s0 | 0x7efb8 (V) and 0x7effa (V) | 0x7efb8 `str r0, [r4, #0x1c]` (**r0 = 480.0**) and 0x7effa `str r3, [r1, #0x1c]` (**r3 = 480.0**), D. | C x2 | +0x1c (V) |
| P16 | 0x40f6f0 | MenuClass::DrawWorldMap +0xb0 | SetScissor(gfx,0,0,384,384): x 0 -> -dx | x1 | 0xe5f6e (V) | the `bl SetScissor` call: **r0 = gfx (= r6 through the whole function, D)**, **r1 = 0 (x)**, r2 = 0, r3 / stack = 384. Hook: `if r1 == 0: r1 = -dx`. | C | none |
| P17 | 0x40f6f8 | DrawWorldMap +0xb8 | PushMatrix + Translate(-dx,0,0) before the pane draws | x19 = gfx | 0xe5f76 (V) | the `bl PushMatrix` call, **r0 = gfx (r6)**. Hook runs guest PushMatrix 0x725a1 and Translate 0x72679 (r0 gfx, r1 = f32(-dx), r2 = 0, r3 = 0) then the original PushMatrix runs (the pair is balanced by P18 + the original pop). | C | none |
| P18 | 0x40fc54 | DrawWorldMap +0x614 | PopMatrix | x19 | 0xe66a2 (V) | the `bl ResetScissor` call, r6 = gfx (D). Hook: guest PopMatrix 0x725dd (r0 = r6). | C | none |
| P19 | 0x40fc64 | DrawWorldMap +0x624 | flat edge strip (384 - dx, 0, 4 + 2dx, 384) then right panel frame x + dx | x19 gfx, x2 = x | 0xe66cc (V) | the `bl DrawWindow` call: **r2 = 388 (x)** (`lsls r2, r1, #2` with r1 = 0x61), r3 = 44 (y), r1 = gfx (r6), D. Hook: host-called FillRect8 (flat colour 0x182038ff via the 9-word call; `g_raw_fill`), then `r2 += dx`. | C | none |
| P20 | 0x40fda8 | DrawPlayerIconList +0xe8 | strip start 640 - 44 n, right-anchored +dx | w26 | 0xe678a (V) | `ldr r0, [sp, #0x20]` right after `subs r4, r1, r0` (0x296 - 44 n, D): **r4 = the strip x (+22)**; hook: `r4 += dx`. How r4 is consumed later is UNVERIFIED (it is decremented by 0x16 at 0xe67ae and used as r3 of the next call). | C | none |
| P21 | 0x403408 | CalcPlayerIconTapIndex +0xe0 | SetTouchRect x of each icon + dx | s0 | 0xdc844 (V) | the `bl SetTouchRect` call, **r1 = x (float bits from i2f at 0xdc82a)**, r2 = 0 (y), r3 = 44.0 (w), stack h / prio (D). Hook: `r1 = f32(r1) + dx`. | C | none |
| P22 | 0x3dbe7c | TitleSceneDraw +0x588 | title cloud icon x + dx | s0 | **? row 3** | **ABSENT** in 1.1.3 (B45): no 572 literal in TitleSceneDraw. Nothing to port; wait for B47's confirmation. | blocked | n/a |
| P23, P24 | 0x3daf30, 0x3daf40 | TitleScene +0x440 / +0x450 | icon tap bounds | s2 | **? rows 1, 2** | **ABSENT** (no icon, no tap test). | blocked | n/a |
| P25 | 0x4135a8 | MenuWidget::Update +0x104 | `IsPointIn(touch, 0, 0, 640, 384)`: a press may start anywhere on the wide canvas | s0, s2 | **? row 9** | B45: no such `IsPointIn` in 1.1.3's `MenuWidget::Update`; it has one `IsPointIn` at 0xe91b8 (the item test). The "press start" area may be absent (then no hook is needed: touches outside 640 do nothing, as in 4:3), or it may be the touch-rect system (`SetTouchRect`, E21). | blocked (B47) | n/a (12-10 order B: 1.2.0 also widens y, -dy / 384 + 2dy; 1.1.3 has no such site, as for x) |
| P26-P32 | 0x402314, 0x402554, 0x402564, 0x4021bc, 0x402340, 0x402518, 0x402528 | MenuClass::ExecWorldMap | touch results are in the pane's coordinates, which moved by -dx: x += dx | s0 (x) | see below | all 7 are "after the call returns" points; 1.1.3 **writes the vector2 through a hidden pointer** (an `sp` slot, `add r0, sp, #N` before the call). Hook: `wr_f32(sp + N, rd_f32(sp + N) + dx)`. | C (or O: it only writes memory) | below |

ExecWorldMap rows (all D, `sp` unchanged between the call and the hook because the `push/pop` pairs are balanced):

| 1.2.0 | 1.1.3 hook addr | after which call | buffer |
|---|---|---|---|
| 0x402314 | 0xdb8b0 (V) | GetPosition (0xdb8ac) | sp + 0x88 |
| 0x402340 | 0xdb8da (V) | GetBeforePosition (0xdb8d6) | sp + 0x80 (r4) |
| 0x4021bc | 0xdb982 (I) | **GetStartPosition** (0xdb97e) | sp + 0x88 |
| 0x402518 | 0xdbd14 (V) | GetBeforePosition (0xdbd10) | sp + 0x80 |
| 0x402528 | 0xdbd2e (V) | GetBeforePosition (0xdbd2a) | sp + 0x78 (r6) |
| 0x402554 | 0xdbd5c (V) | GetPosition (0xdbd58) | sp + 0x68 (r6) |
| 0x402564 | 0xdbd72 (V) | GetPosition (0xdbd6e) | sp + 0x60 (r5) |

Count: 22 + 32 = 54 points. E16 (DrawMemberInfo) is controller-UI only and E22 / P22-P24 do not exist in 1.1.3; P25 is unresolved.
New in 1.1.3: the `MtxPrimitive::Init` (0x76f24) capacity hook, and the DrawImageEx call-site hook (0x80fcc) replacing E6.

## 3. Phases

**Phase 0, host plumbing (no game hooks yet):** `rt_widescreen_set`/`ws_width` shared; `rt_enhance_frame_begin` called before each render in `main_proto.c` / `main_win.c`;
`g32_call` with stack arguments; helper to read / write 32-bit guest values and float bits; the `in_*` re-entry guard pattern with save/restore of r0-r3 and sp.

**Phase 1, correct 16:9 FIELD (16 points + the Init hook):** E1, E2, E3, E4, E18, E12, E19, E20, E9, E22(N/A, drop), P2, P3, P11, P12, P13, P1.
That is field draw (E1 E2 + `Init` capacity), menu buttons / slide pad (E18 E12 P1 + the field pad widening in E12), FillRect edges (E3 E4 E9), viewport (frame_begin + gl1,
no hook), money / minimap / timer UI (E19 E20 P11-P13), card minigame hit test (P2 P3). The minimal first cut is E1 E2 E3 E4 + `Init` + frame_begin (a correct wide field with
fades); E18 / E12 / P1 add the menu buttons and slide pad. P11 is blocked on rows 14/16 (timer struct), so start phase 1 without it.
Blocked rows in phase 1: only P11. Unverified: E9 arg order, E12 vtable/id words.

**Phase 2, battle (13 points):** E6 (as the DrawImageEx call-site hook; mirrored sides is the owner's choice), E7, E8, E10, E11, E21, P5, P6, P7, P8, P9, P14, P15.
Blockers: the BTLACT array base / stride and enemy flag +0x10 (OPEN row 17 and an unlisted array base/stride) for P5-P8; the formation rows are derived (D). The enemy-shift part
(P5-P9) is independent of the mirrored bg and can follow it: E6 + E7 + E8 + P14/P15 give the correct wide battle with window bleeds, then the enemy shift.

**Phase 3, menus (6 points + layout machinery):** E5, E15, E17, P4, P10, and E16 (skip). The edge-anchor rule needs the layout table (row 66) and a data check that 1.1.3's `layout.dat`
ids are the same ids as 1.2.0. P10's widget table is already located (D). Without layout patching, menus are the centred 4:3 picture (FillRect edges from phase 1); layout patching is the optional anchoring.

**Phase 4, world map (15 points):** E13, E14, P16-P21 and the seven ExecWorldMap touch points (P26-P32). No blockers (all V/I, D re-derived), but the right-panel group relies on E12 (phase 1).

**Phase 5, title (4 points):** P22-P25. All `?` / ABSENT; the title already looks right from the FillRect rule (white / black fills). Probably no hooks at all in 1.1.3.

| Phase | Points | Of which blocked |
|---|---|---|
| 0 plumbing | 0 | none |
| 1 field | 16 (+ Init hook) | P11 (rows 14, 16) |
| 2 battle | 13 | P5-P8 partly (array base / stride, row 17) |
| 3 menus | 5 (+ E16 skipped) | layout machinery (row 66) |
| 4 world map | 15 | none |
| 5 title | 4 | all (rows 1, 2, 3, 9), probably ABSENT |
| N/A | E22 | n/a |

## 4. Blockers (waiting on B47, OPEN-ROWS numbers)

- Row 66 (`GameClass+0x4de60`, the layout.dat table pointer) -> E15, E17, P10's `layout_id_patched`, the whole `g_lay` anchoring.
- Rows 14 and 16 (small offsets `0xd`, `0x12`; the timer struct) -> P11 (DrawTimer).
- Row 17 (BTLACT `+0x14` enemy flag; D suggests +0x10) and the unlisted BTLACT array base / stride -> P5-P8.
- Row 50 (formation rows +0x6cf0; D gives +0x6308, B47 to confirm).
- Rows 1, 2, 3, 9 (title icon x3, MenuWidget::Update press area) -> phase 5.
- Avoided by method change, so not blocking: rows 21, 22 (texture w/h), 36-38 (shake), 25, 60 (primitive capacity / prims pointer), 43, 44 (widget table; D done), 13 (FieldClass+0xc; D).
- Still wanted as observe-hook checks (not OPEN rows): item id / vtable words (E12), `SpriteClass::BoxFSet` arg order (E9), DrawString x argument slot (P13), `r6 == BTLACT` at 0x87300 (P7), original `u/uw` args at the DrawImageEx call (E6).

## 5. What looks structurally different in 1.1.3

1. No border art and no `SetFixViewPort` call in `MainScene::Paint` (so no pillar hook).
2. No title cloud icon / tap test (rows 1-3); `MenuWidget::Update` has no 640x384 press area (row 9).
3. `SetBtlEnemyParam` stores the base position directly (no sprite-centre adjust); the base x/y are at BTLACT+0x5ec/+0x5f0. `BattleScriptExec` mode 3 converts x with `i2f` before the store (hook the int before the conversion, in r0); mode 2 keeps x in a stack slot (hook = stack-slot edit).
4. `BattleMain`'s panel tail is duplicated: 4 store sites instead of 2 (586.0 and 480.0 each twice).
5. Touch positions return `vector2` through a hidden pointer, so the 7 after-call hooks edit memory, not a register.
6. `FillRect8` and `DrawWindow` pass their later arguments on the stack (more than in the arm64 build): the corner-colour rewriting and the `w` edit change.
7. `DrawBtlBg` is one `DrawImageEx` call in 1.1.3; hook the call, not the function.
8. Tile batch capacity can be raised at `MtxPrimitive::Init` (no struct offsets).
9. `FieldClass`, `BattleClass`, `MenuClass` bases and all pointer-bearing offsets shift by 4-byte pointers (offsets table in OFFSETS.md).
10. `AddWidget` table at MenuClass+0x810 (1.2.0 +0x8a4), same stride 0x18, same field order (id, x, y, w, h, flags).
11. Hot hooks: FillRect (both), DrawWindow, DrawLayoutData (P4) fire per draw; measure after phase 1 (P3: <= 0.25 us per call). P4 can be avoided by never writing a negative x into a record.

## Status P0 + P1 (field), 12-09
src/v113/enhance113.c, off unless `FFD113_WIDESCREEN=fit|A:B` (e.g. 16:9, 21:9; `FFD113_ENH_LOG=1` logs the hooks); off installs nothing.
Hooks: DrawMapField 0xa9ffd (nested call, field+0xc = W, gl1_set_wide around the body), MtxPrimitive::Init 0x76f25 (r3 capacity
0xccc -> 0x3330), FillRect 0x7387d / FillRect8 0x73945 and BoxFSet 0xef635 (edge rule; FillRect8 colours at [sp+4..+16]), FieldSceneInit
0xa08c5 + AddItem 0xe9439 (pad widened to [-dx, 640+dx], buttons +dx), DrawMoneyWindow 0xb2379 (+ 0xb2422 / 0xb2456 -dx), DrawMiniMap
0xb27ad (translate by the minimap side word 0x28c0dc), SetTriggerKeyPush 0xacf2e / 0xacf34, JobsMenuSlidePad::Update 0xedf36, DrawTimer
0xb222c (r6 = FieldClass: flags +0, counter +8, B47). frame_begin computes W = 384 x aspect each frame and calls gl1_set_canvas.
SceneDraw needs no hook (every frame opts in); SetFixViewPort is not used by 1.1.3.
- Gate: 4:3 route shots byte-identical to the pre-hook binary (widescreen unset). Town 500 (`--map 11000:500:33:31:0`) at 16:9 and 21:9
  matches 1.2.0 (map to both edges, Menu at the right edge, no stretch or clipped tiles). Map 300 at 21:9: black side bands are the map's
  own edge, also in 1.2.0 (29 | 29 px); 1.1.3 has 34 | 26 px: the narrow map is centred; the 34 | 26 shot was one frame of the game's own scroll sway (see "Off-centre narrow map" below; closed).
- Cost (route, 16:9): render avg 0.70 -> 0.74 ms.
- Not reached on the test routes yet (addresses checked in the disassembly only): money window points, DrawTimer, SetTriggerKeyPush, BoxFSet.
- Open: items built at one dx are not re-anchored when ffd113-win is resized (1.2.0's anchor/widget resync not ported).

## Status P2 (battle), 12-09
src/v113/enhance113.c (same switches as P1; off installs nothing). Hooks (1.1.3 vaddr; guest function addresses called nested carry the Thumb bit, 0x7de69 etc.: an even
address runs the body as ARM and dies with "first instruction raised an SVC"):
- 0x80fcc DrawBtlBg's single `bl DrawImageEx` (C, no function hook): r0 gfx, r1 tex, r2 x0, r3 y0 (float bits), stack [sp] W, +4 H, +8 u, +0xc v, +0x10 uw, +0x14 vh,
  +0x18 flag, +0x1c col, +0x20 mode (verified in the disassembly; u = 0, uw = iw at the original call). The hook draws a mirrored copy (flag 1) at x0 -/+ W through
  the real function 0x7451c|1 (13-word g32_call), and insets u / uw of all three quads by half a texel (as 1.2.0: no dark bilinear seam), then lets the original run.
  No texture w/h, shake or zoom offsets needed (the original's own x0 / W carry them).
- 0x7f8e8 BattleSceneDraw (N: g_in_battle for the DrawWindow rule). 0xc2c10 GameClass::DrawWindow (C, entry): r2 = x, w = [sp]; x <= 0 -> x - dx, w + dx; x + w >= 640 -> w + dx.
- 0x7de68 BattleSceneInit and 0x8bd48 SetBtlPlayerCommand (N, g_pane_add); NEW vs the plan: 0x8e6a4 InitTargetCursor(this, int) (N) also builds widgets (the target
  list id 5 + Back + the auto toggle, rect literal 498,54,140,220); without it the target list stayed at 4:3 x. AddItem (P1 hook) now also moves items while g_pane_add:
  +dx, except an item whose x + w <= 320 (the auto toggle at x 4): x - dx (left edge). The 1.2.0 code moves all +dx; no 1.2.0 shot of that item exists to compare (open).
- BattleMain panel x 586.0 / 480.0: 4 pre-store hooks, 0x7f00e and 0x7efb8 (value in r0), 0x7f09c and 0x7effa (r3): + dx. Hit 0 times on the goblin runs (the panel id 100 is
  built at 586 but BattleMain's state-change stores did not run in these shots), so the 4 sites are unverified at run time.
- 0x7be7e SetTouchRect (C, entry): r1 x, r2 y, r3 w bits, h = [sp]; the 1.2.0 table (0,0,498,384 / 0,38,498,346 / 0,0,640,384 widened to both margins; 498,274,142,110 + dx). The log
  shows exactly 0 0 498 384, 0 38 498 346 and 498 274 142 110 in a battle (all matched); the rect literal 498,54,140,220 is not a SetTouchRect, it is the item size (moved by AddItem).
- Enemy shift: 0x917ac SetBtlEnemyParam (this = [sp+0x24], formation +0x6304 / rows +0x6308, back-attack byte +0x7390 & 4; same id list and k = dx + 40 clamp as 1.2.0) computes g_en_s;
  0x7ecb6 InitBtl after InitBtlStatus (this = r6) shifts the BTLACT array (base BC+0x180, stride 0x780, **12 slots** (16 would overrun the formation at +0x6304), active byte +0, enemy flag
  +0x10 == 1, x +0x5ec); 0x87300 (script mode 3, r0 = x int, r6 = BTLACT), 0x864d8 (mode 2, stack [sp+0xec], r5 = BTLACT), 0x8eecc (DrawTargetCursor left clamp 6 - s).
  Runtime check of the open rows (FFD113_ENH_LOG): slot 0 = player (active 1, enemy flag 0, x 0, y 80), enemies in slots 5, 6 (flag 1, active 1), slots 1-4 and 7-11 inactive, so the
  enemy slots start at 5 (not right after the party) and the array holds at least 7; the loop limit was 12 and no slot above 6 was ever active. Back attack byte on the first fight 0x1a (bit 2 clear).
  The script-move hooks (0x87300, 0x864d8) were hit 0 times: unverified at run time (r6 / r5 = BTLACT taken from the disassembly only).

Gates (all under build/v113-probe/ws2/):
1. 4:3 identity: story / worldmap / battle / b18000 / end byte-identical to ws/base (ws2/idf.log, final binary; ws2/id.log + id2.log with earlier builds).
2. 16:9 and 21:9 battle vs 1.2.0 (same moment, goblins x2, sips -Z 560 / 640): b169/s.png vs r169/run/s/b1.png (1.2.0 command list; the 1.1.3 shot is the target list because Sol is alone
   and starts earlier), b219/s.png vs r219/run/s/b1.png. Background reaches both edges (edge2.py: 0 black columns both sides in every shot), mirrored sides, both goblins at the same pixels as 1.2.0,
   the pane (target list + Back) at the right edge, bottom panels bleed to both edges, the auto toggle at the left edge. 1.2.0 has 3 party members at that point in its route, 1.1.3 one (different game state, not a bug).
3. The route's own random battle at 16:9 (ws2/route_16_9, taps 16400+): battle.png (16649, Nutkin), battle won, end.png on the world map (wide, Menu at the right edge), exit 0, no crash.
4. Cost (route, render avg, 1280x720): off 0.71 ms, 16:9 0.74 ms. Per-frame battle hooks: DrawBtlBg 1770 hits / BattleSceneDraw 3556 / DrawWindow 6866 / DrawTargetCursor 264 in a 800-frame battle.
Open: the BattleMain 4 panel sites and the 2 script-move sites unreached; the auto toggle left-anchor vs 1.2.0; a battle with an enemy that moves by script (e.g. a boss) and the back-attack case are untested;
1.1.3 enemy ids in the "x - 8" list are the 1.2.0 ids (not re-checked against 1.1.3 data); touch rects for the enemy tap areas not shifted by hand (they come from the shifted BTLACT).

## Before widescreen is called done (ORCH 12-09)
- Every hook point hit at runtime with a shot. Still 0 hits: money window (0xb2379 / 0xb2422 / 0xb2456), DrawTimer 0xb222c,
  SetTriggerKeyPush 0xacf2e / 0xacf34 (card-game field), BoxFSet 0xef635, BattleMain panel stores (0x7f00e / 0x7efb8 / 0x7f09c / 0x7effa),
  enemy script moves (0x87300 / 0x864d8). Reach them with --map / --flag / --var / --battle (a boss, a back attack).
- Polish after P4: root-cause the narrow map off centre (map 300 at 21:9: 1.1.3 34 | 26 px, 1.2.0 29 | 29): dx rounding or view x origin.
- P2 deviation to confirm against 1.2.0: the battle target-select left toggle (x + w <= 320) is anchored to the left edge (x - dx) instead
  of 1.2.0's uniform +dx; no like-for-like 1.2.0 shot yet (the 1.2.0 route's fixed taps do not pass the title at 1680x720).
- Launcher list (not now): ffd113-win re-anchoring after a window resize.

## Status P3 (menus), 12-09
src/v113/enhance113.c (same switches as P1; off installs nothing). Hooks (1.1.3 vaddr; nested guest calls carry the Thumb bit):
- layout.dat table = `*(GameClass + 0x488dc)` (guest pointer; BE16 count, 14-byte records from +2, x = BE s16 at record + 5; ids identical to 1.2.0). `layout_apply` patches
  from a pristine copy (never accumulated; the first sight / a reloaded table resets it): global ids every frame from `enhance113_frame_begin` (0x93 -dx = Item "Use"; 0x33..0x3c
  command grid, 0x43 / 0x45 / 0x46 job tabs: +dx), the scoped ids (0x2b..0x31 command-window frames, 0x24..0x29 Time / Gil labels: +dx) only inside
  0xe1bcc MenuClass::DrawMainMenu(this, gfx, int) and 0xd2a64 MenuClass::InitMenuItemCtrl(this, int) (N, `in_dmm` / `in_imic`; 0x2a is also DrawSaveSlotInfo's).
  Not ported: the 1.2.0 member-row / command-window records (controller UI only), widget / anchor resync on a window resize (open, as P1).
- 0xdee70 MenuClass::AddWidget at `str r2,[r1,#4]` (C): r2 = x, r5 = id, w = [sp+4], flags = [sp+0x10]; flags & 3 widgets not driven by a patched record: x <= 8 -> -dx,
  x + w >= 624 -> +dx (Change left, Back right); ids 0x142 / 0x143 / 0x192 excluded as in 1.2.0.
- 0xdc5d8 MenuClass::MoveSlide (R, whole body replaced when state +0xb3c == 3; offset +0xb40, dir +0xb44): slide to N = 160 * ceil((640 + dx) / 160) (800 at 16:9 and 21:9), state 4.
  The call from SelectMember goes through a PLT stub (0x106a7c) and still reaches the hook.
- 0xc74c8 GameClass::DrawLayoutData at `adds r5,r4,r0` (C): r4 = record x as u16, sign-extended (the Use button at x < 0).
- Test knob `FFD113_TEST_SLIDE=1`: hook at 0xdc292 (SelectMember's party-count compare) makes r0 >= 2, so the swipe runs with the one-member test party (the 1.1.3 route has no second member).
Gates (all under build/v113-probe/ws3/; scripts m.sh, menu.sh, sub.sh, slide.sh, r120.sh, gate.sh; pngdiff.py = numeric PNG diff; menu = `--map 4000:500:33:31:0 --mode 4600:0x30000`, route taps ended at 3500 via TE=):
1. 4:3 identity: route (widescreen unset, final binary) story / worldmap / battle / b18000 / end byte-identical to ws/base (gate.out, id.log).
2. 16:9 main menu a169/menu.png vs 1.2.0 r169/run/s/menu.png: command grid (x >= 760 px) differs only at the cursor hand (589 px; it animates), bottom bar Change / Back (y >= 625) 0 px
   different; the left panel differs only by party size (1.2.0's route has 3 members, 1.1.3 one). Item page i169/page.png vs r169i/run/s/page.png: 680 px (title + hand). Use at the left edge,
   Back at the right edge. 21:9: a219/menu.png vs r219/run/s/menu.png and i219/page.png vs r219i/run/s/page.png (576 px, hand / title) match the same way (1.2.0 via route120-x.sh, taps scaled).
   Taps: Item opened by a tap on its cell, Back closed it (i169/back.png); at 21:9 a Back tap at x 1640 px (inside only the moved button) closed the page (i219/back.png = a219 menu except the hand).
   Page slide (Stats, Sol, swipe, FFD113_TEST_SLIDE=1): s169 / s219 log "MoveSlide off -213 .. -853 dir -1 n 800", p3.png shows the page leaving, p7.png == p0.png (0 px), at 16:9 and 21:9. No 1.2.0 shot of the slide (needs 2+ members there too).
3. After closing the menu (Back tap): g169/field.png wide (map to both edges, the Lux banner), then --battle 1: g169/battle.png wide (bg to both edges, panels bleed): P1 and P2 intact.
4. Cost (route, 1280x720, render avg): off 0.71 ms, 16:9 0.74 ms (c_off.log, c_169.log).
Open: no real second party member (MoveSlide only checked through the test knob; the incoming page is not shown with 1 member); other pages (job, equip, ability, magic, config, shop,
save slots) not shot at wide: only main + item + stats; menu widgets are not re-anchored after a window resize.

## Toggle check (battle target-select left toggle, 12-09, ws4)
Like-for-like shots at 1280x720 (16:9) and 1680x720 (21:9), target-select screen (Attack tapped twice), in build/v113-probe/ws4/shots/: toggle_120_169.png,
toggle_120_219.png (1.2.0, route120-x.sh + ws169/ws219.ini, `--battle 10400:1`, Attack tap at 10700/10740 x 1142 (16:9) / 1542 (21:9)), toggle_113_169.png,
toggle_113_219.png (1.1.3, b169.sh; the 21:9 run needs XO=200 for the title taps). Finding: 1.2.0 does NOT put the toggle at the left edge and does not
add a uniform +dx either: it leaves the target list and the toggle at their 4:3 positions inside the centred 4:3 area (toggle at 47 px of 1280 at 16:9 = 4 x 1.875 + dx x 1.875;
the list right edge 615/640, bottom panels bleed). 1.2.0 never hooks InitTargetCursor, so those widgets are unmoved. 1.1.3 with the P2 rule: toggle at the left edge
(6 px), list at the right edge; with a uniform +dx (tried and reverted): toggle at about 90 px. Neither equals 1.2.0, so the rule is the orchestrator's call; the code
is left at the P2 rule (left anchor). The late-save route (ws4/a.sh) loads and enters battle (formation 30 = Leprechauns) but the party never offers a command
(auto/ATB state), so the route-based shots were used.

## Status P4 (world map), 12-09, ws5
src/v113/enhance113.c (same switches as P1; off installs nothing). 15 points, all as planned (1.1.3 vaddr; guest bodies called nested carry the Thumb bit):
- 0xe5f6e DrawWorldMap SetScissor (C): r1 0 -> -dx. 0xe5f76 (C): guest PushMatrix + Translate(-dx) before the original push; 0xe66a2 (C, the ResetScissor call, r6 = gfx): guest PopMatrix.
  0xe66cc (C, the panel DrawWindow: r1 gfx, r2 388): a flat 0x182038ff FillRect8 (384 - dx, 0, 4 + 2dx, 384) through the real 0x73945 (9 words), then r2 += dx.
- 0xd43e0 SetWorldMapParam and 0xe7cd8 CreateWorldMapPlaceList (N, `g_grp_add`): AddItem moves every widget built meanwhile +dx (tabs, place list, scrollbar, Back).
- 0xe678a DrawPlayerIconList (C): r4 += dx (right-anchored strip); 0xdc844 CalcPlayerIconTapIndex SetTouchRect (C): r1 = f32(r1) + dx.
- ExecWorldMap touches, 7 post-call points (0xdb8b0 / 0xdb8da / 0xdb982 / 0xdbd14 / 0xdbd2e / 0xdbd5c / 0xdbd72, u = sp offset 0x88 / 0x80 / 0x88 / 0x80 / 0x78 / 0x68 / 0x60):
  the hidden-pointer vector2's x += dx in guest memory.
- Test route: `--map 4000:500:33:31:0 --mode 4600:0x30007` (build/v113-probe/ws5/wm.sh; the field menu entry is the same mode 7 of SetNextMode; `--field-mode ..:0x30007` on 1.2.0).
Gates (build/v113-probe/ws5/):
1. 4:3 identity: route (widescreen unset, final binary) story / worldmap / battle / b18000 / end byte-identical to ws/base (gate.out, id/).
2. Viewer vs 1.2.0 (r120.sh: late save, `--field-mode 2500:0x30007`; 21:9 taps +200): a169/s.png vs r169/run/s/wm.png: 658 px differ (threshold 40), all inside bbox (261,490)-(411,660) = the player
   marker (different save position); a219/s.png vs r219/run/s/wm.png: 661 px in the same box. Everything else equal: pane at the left screen edge, gap strip, tabs + list + Back at the right edge, nothing cut (a169/s_s.png, a219/s_s.png).
3. Touch (t.sh, 16:9, FFD113_ENH_LOG): a press on the pane at window x 258 reads x 116.27 raw, +22 = 138.3 = the pane-local x of the 4:3 build for the same map point; a drag of 100 px moves the
   read by 53.4 units (= 100 / 1.871), the start / before / current reads all pass the hooks (0xdb982, 0xdb8b0, 0xdb8da logged). Dungeon tab tap (p3.png) and Town tab tap (p4 = p2 state) switch the tab
   at the moved buttons; Back tap (p6.png) closes the viewer to the field. Not testable: the place list is empty on this fixture (as in 1.2.0, NOTES gen 8), and zoom is 1 (no pinch in the host), so no scroll or marker select.
4. P1-P3 intact at 16:9: p1/field.png (map 500, Menu at the right edge), p1/menu.png (main menu), p2/battle.png (goblins, bg to both edges, panels at the right).
5. Cost (route, 1280x720, render avg): off 0.71 ms, 16:9 0.74 ms (c_off.log, c_169.log); the 21000-frame run ends exit 0.
Open: DrawPlayerIconList / CalcPlayerIconTapIndex (0xe678a, 0xdc844) were not hit (the strip did not appear in either build with this fixture: addresses checked in the disassembly only);
the three untouched ExecWorldMap points (0xdbd14..0xdbd72, the place-list / scroll paths) did not fire; widget re-anchoring after a window resize (as P1).

## RP5 speed run with widescreen (12-09, CLI build in /data/local/tmp, removed after)
Route.sh (21000 frames, fixed clock, unpaced, headless, 1280x720), arm64 command-line build of 0ff1a0f:

| | render median | p99 | avg | max |
|---|---|---|---|---|
| widescreen off | 2.39 ms | 5.99 ms | 2.43 ms | 199.98 ms |
| widescreen 16:9 (P1-P4 hooks) | 2.49 ms | 6.14 ms | 2.50 ms | 178.69 ms |

+0.1 ms median (+4%), well inside the 16.7 ms frame; 22 hooks fired on the route. Max = one-off JIT compiles (known issue). The guest
threads (audio decode) are unchanged (p99 243 ms bursts, as before).

## Coverage pass (ws6, 12-09)
Scripts in build/v113-probe/ws6: l.sh (late save, Load Game taps), pg.sh / pg120.sh (menu page, 1.1.3 / 1.2.0 with the same taps), b.sh (new-game route battle). Shots there are `*_s.png`
(sips -Z 560); full-size PNGs were deleted after the numeric diffs (tools: ws3/pngdiff.py, threshold 40). Hit counts = the `[hook]` report at exit.
New test knob (enhance113.c, works with widescreen off too): `FFD113_TEST_FIELD=timer,money` pokes FieldClass (gc + 0x32c08): flags byte +0 |= 2, counter +8 = 100 (timer), byte +0x568 = 1 (money),
like 1.2.0's `--fpoke`. Reason: the game data has no TIMER event (evdump `--find TIMER` over all 15 scenarios: none) and the byte at +0x568 is set by a MoveScript op nobody has mapped. No other code change.
4:3 identity re-run after the change: story / worldmap / battle / b18000 / end byte-identical to ws/base (gate.log).

| point | hits | shot | verdict |
|---|---|---|---|
| money window 0xb2379 / 0xb2422 / 0xb2456 | 1096 / 978 / 978 (knob, late-save field, 16:9) | ws6/t1/f_s.png | OK: window at x 18 from the left edge (4:3 x 40 - dx 22), string moved with it; left 541 px of the frame (money window + timer) pixel-identical to 1.2.0 `--fpoke` run at the same scene (the diff, 636 px, is the player sprite) |
| DrawTimer 0xb222c | 978 (knob; x 558 y 366 flags 2) | ws6/t1/f_s.png (bottom right "00 : 00") | OK (forced; no TIMER event exists in the data; pop-up variant flags & 8 not shot) |
| SetTriggerKeyPush 0xacf2e / 0xacf34 | 448 / 448 | ws6/c3/b_s.png, c4/a_s.png, c4/b_s.png | OK: card game `--map N:350:10:10:0:7`, `--var N:1:40:1000` (coins = var1[40]), tap "Ten coins", then cards: the hand lands on the tapped card at the right column and the bottom-left card, the first card flips on a tap. 12-10 order B: + y hook 0xacf88; exact-spot taps on 4 cards at 1280x720, 2520x1080, 1024x768 (H = 480): 4/4 HIT (FFD113_ENH_LOG), x and y |
| BoxFSet 0xef635 | 0 | - | UNREACHED: no caller found (whole-lib disassembly has no bl / blx to 0xef634 or its PLT 0x489cc; callers are probably only ErrorScene / dead code); forced ErrorScene (mode words 6 at +0x166dc / +0x166e4 / +0x1670c with a heap message pointer) aborts the guest (write32 at 0x24), so the knob was removed. Not battle transitions in 1.1.3 (0 hits in 5 battles) |
| BattleMain panel stores 0x7f09c / 0x7effa (tap path) | 2 / 2 | ws6/p2/s1_s.png (open), p2/s2_s.png (closed handle) | OK: open panel flush with the right edge, closed handle (54 px) at the right edge |
| BattleMain panel stores 0x7f00e / 0x7efb8 (drag path) | 1 / 2 | ws6/p3/s1_s.png | OK: `--hold` drag on the handle took these two sites; same flush-right result |
| script moves 0x87300 (mode 3) | 1 | ws6/g3/s2_s.png | OK: Gigantuar (scenario 15, formation 11, `--map ..:200:10:10:0:15` then `--battle`), run-in ends at x 160 with s 0; final position the same as 1.2.0 at the same moment (checked by eye; the 1.2.0 shot was not kept) |
| script moves 0x864d8 (mode 2) | 0 | - | UNREACHED: no enemy uses a mode-2 move in the data (B38: only party guests of Baugauven f155 / Drake f50 / f64 do); both formations ran 1800 frames from the late save without reaching the script. Hook is a no-op for non-enemies |
| DrawPlayerIconList 0xe678a / CalcPlayerIconTapIndex 0xdc844 | 546 / 4 | ws6/j1/b_s.png | OK: the strip is the member selector of the Job / Equip / Ability / ... pages (4-member late save), not the world-map viewer; right-anchored at 16:9 and 21:9, 0 px different from 1.2.0 |
| ExecWorldMap 0xdb8b0 / 0xdb8da / 0xdb982 | 19 / 19 / 1 | ws6/w2/s.png | OK (as P4: read x + dx) |
| ExecWorldMap 0xdbd14 / 0xdbd2e / 0xdbd5c / 0xdbd72 | 0 | - | UNREACHED: 2 runs with drags on the pane, taps on tabs / list / scrollbar region; the place list is empty on this save and zoom stays 1 (no pinch), so these paths (later in the function, after the list / scroll code) do not run |
| menu pages 16:9: job, ability, magic, equipment, status, config, item, quick-save popup, Load slots + confirm | page hooks all hit | ws6/j1/b_s.png, p_*/b_s.png, ls1/a_s.png, ls1/b_s.png | OK / FIXED none: each page 0 px different from 1.2.0 (late save, same taps, frames a / b / c), except Item 1038 px = hand cursor and title row (as before) |
| menu pages 21:9: job, equipment | - | ws6/w219_jb/b_s.png, w219_eq/b_s.png | OK: 0 px different from 1.2.0 (3 frames each) |
| page slide, 4-member party | MoveSlide 273 | ws6/sl1/d1_s.png | OK: slide runs to n 800 (offsets -213 .. -533 logged); the end state (d3) differs from 1.2.0 in 753 px in a thin band (the two builds' drag simulations differ in timing: `--hold` vs `--drag`), mid-slide frames differ for the same reason |
| shop | - | ws6/sh1, sh2 | UNREACHED: map 503 pos 7,5 dir 0 plus taps at the pad centre (892,476) did not open the clerk (that is the d-pad, the confirm touch was not found); `--mode 0x3000d` without shop data is black |

Fixes: none needed; every point that could be hit is correct (or matches 1.2.0). Open: BoxFSet, script mode 2, the four ExecWorldMap late reads and the shop page stay unverified at run time.

## Off-centre narrow map: cause and fix (12-09)
Cause: not a centring bug, no code change. Map 300 at 21:9 (W = 896, dx = 128) has `GetScrollPosX` = -16 = (864 - 896) / 2 in 1.1.3 (the map is exactly centred; 960 and 1024 give -48 / -80 by the same rule), and 4:3, 16:9 and 21:9 all draw it symmetrically. The 34 | 26 px shot was one frame of the game's own camera sway on this map: from about the 227th field draw after the warp, `GetCurrentScrollX` (+ the shake term) alternates -16 / -14 / -16 / -18 every ~12 frames (+-2 units = +-4 px at 1680). The sway is the same at 4:3 (FFD113_WIDESCREEN unset size: scroll 112 / 110 / 114) so it is the game's, not widescreen's. W rounding is fine (W = 896 exact, dx = ceil(128) = 128; 1.2.0 uses the identical `ws_width`, `ws_dx` and `field+0xc = W`).
Evidence (21:9, 1680x720, shots every 20-150 frames after frame 11150): black columns 30|30 at 11 of 13 shots, 34|26 at frame 11300 in the first run, 26|34 at 11450 in another: the band swings both ways about the centre. 1.2.0 shows 29|29 on all 34 shots between frames 10500 and 10600 and 9 more to 10780, so it sampled no sway frame (its route reaches this map at a different state; not investigated further). The 1 px difference between 30 and 29 is 1.2.0's map layer path (1.1.3 does not tag the map sheet, gl1 `map_tiles` tag 0).
Measure with several shots (`--shot` at 3-20 frame steps) and compare the median, not one frame. Wide map (town 500) untouched; 4:3 gate unchanged (no src change).

## Shop page (ws8, 12-09)
Reached for real in both builds, no `--mode`: fixture `build/fixtures/armorer503` (map 503, player at 7,5 facing up, the armoury clerk behind the counter), Resume title taps
(700:640:400, 820:1015:398, 880:1015:398, 1000:945:347, 1080:640:360), then the shop opens on 1.2.0 with `--key 1700:a:2` and on 1.1.3 with a tap on the clerk, `--tap 1700:640:230`
(1.1.3 has no `--key`; the fixture suspend save loads on 1.1.3 unchanged). Buy list = frame 1850, quantity page = 1900 tap on the first row, Sell tab = tap at (1017, 89) at 1850.
Scripts: build/v113-probe/ws8/s.sh (one run, both builds), w.sh, ser.sh (12-shot series), sell.sh. 16:9, 1280x720, 1.2.0 with ws169.ini, 1.1.3 with FFD113_WIDESCREEN=16:9. Shots (`_s` = sips -Z 560):
Buy list a169_113/p1_s.png vs a169_120/p1_s.png, quantity page p2_s.png, Sell page c169_113/f0_s.png vs c169_120/f0_s.png.

Result: the shop pages are the same in 1.1.3 and 1.2.0; no code change (enhance113.c has no shop hook, the 4:3 gate is untouched, nothing to re-run).
- Buy list: 2597 px differ (threshold 40) in five cells: the four party sprites (x 128-192, idle animation) and the Buy-tab hand (x 384-448, y 60-120, 862 px = the hand's blink).
- Quantity page (Sell tab greyed = the inactive flag path): 862 px, all in the Buy-tab hand box.
- Sell page (Sell tab hand lit, Buy tab plain): 863 px, all in the two hand boxes at the Sell tab.
- The hand differences are blink phase: in 12-shot series (6-frame steps, b169_* for the Buy tab, c169_* for the Sell tab) the tab region (Buy box 384..520 x 60..125, Sell box 768..1100 x 60..125) is 0 px different for every 1.1.3 shot against the 1.2.0 shot with the same blink phase (the pairs alternate 862 / 0 px).
So the tab frames, the Gil / member panels, the list rows (2 columns on Sell), the scrollbar, the Details / Equipment / Back pills and the Back pill at the right edge all match 1.2.0 at 16:9 (both builds draw the shop at the full window width; the Buy-tab and Sell-tab draws of B47's DrawShopBg loop, 0xe03ce / 0xe0444 / 0xe0448, need no hook). Not shot: 21:9 shop, the Equipment sub-page, the Accept (buy) result.

## Slide settle check (ws8, 12-09)
Cause of the 753 px: not the slide. With the same input timing in both builds the frames match everywhere except the blinking page arrows.
Method: late save, Job page (pg.sh / pg120.sh, Job cell 910,53), then one swipe with identical event timing: 1.1.3 `--hold 2700:2730:700:400:-400:0` (down at 2700, finger at x 300 for frames 2701..2729, up at 2730)
and 1.2.0 `--drag 2700:700:400:300:400:1:29` (down 2700, move to x 300 at 2701, up at 2730). Shots every 20 frames from 2740 (script build/v113-probe/ws8/slide.sh, shots in ws6/sl2 and ws6/sl2_120, only the s6 small shots kept).
Diff (threshold 40) 1.1.3 vs 1.2.0 for s0..s7 (frames 2740 .. 2880): s0 753, s1-s5 0, s6 753, s7 0 (bbox of the 753: x 46..1233, y 95..119 = the two page arrows beside the member box).
In-build s5 vs s6: 1.1.3 1111 px (arrow band + hand), 1.2.0 358 px (hand only): the arrow blink phase differs by a frame or so, in s6 the 1.1.3 arrows are lit and the 1.2.0 ones dim
(ws8/arrow_113_s6.png, ws8/arrow_120_s6.png). Mid-slide s0 (frame 2740) is otherwise 0 px different, so the slide path, offsets and final page match; 1.1.3 logs MoveSlide off -213 .. -853, n 800.
The earlier 753 px (and the mid-slide differences) were the old `--hold` vs `--drag` timing mismatch plus this blink; nothing to fix.
