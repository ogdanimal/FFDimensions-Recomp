#!/usr/bin/env python3
"""FFDimensions-Recomp: static ARM64 -> C recompiler for libjniproxy.so (FFD Android 1.2.0).

Usage: ffdrecomp.py <libjniproxy.so> <functions.tsv> <jumptables.txt> <out dir>

Output (in <out dir>):
  funcs_NNN.c   recompiled functions, ~150 per file
  funcs.h       prototypes
  functable.c   sorted (offset, function) table for indirect calls, and the PLT -> import map
  imports.txt   the imported symbols the generated code calls
  report.txt    coverage: unimplemented mnemonics, unresolved branches

Every guest function becomes `void f_<offset>(ctx_t *c)`. Guest registers live in the ctx; flags are
function locals (they are dead across calls under AAPCS64). Guest pointers are host pointers: the image
is mapped at g_img and image addresses are emitted as IMG(offset).
"""
import bisect
import collections
import csv
import os
import re
import sys

from capstone import CS_ARCH_ARM64, CS_MODE_ARM, Cs
from capstone.arm64 import (ARM64_OP_FP, ARM64_OP_IMM, ARM64_OP_CIMM, ARM64_OP_MEM, ARM64_OP_REG,
                            ARM64_OP_SYS, ARM64_EXT_UXTB, ARM64_EXT_UXTH, ARM64_EXT_UXTW,
                            ARM64_EXT_UXTX, ARM64_EXT_SXTB, ARM64_EXT_SXTH, ARM64_EXT_SXTW,
                            ARM64_EXT_SXTX, ARM64_SFT_LSL, ARM64_SFT_LSR, ARM64_SFT_ASR,
                            ARM64_SFT_ROR, ARM64_SFT_MSL)
from elftools.dwarf.callframe import FDE
from elftools.elf.elffile import ELFFile
from elftools.elf.relocation import RelocationSection

CC = {1: "EQ", 2: "NE", 3: "HS", 4: "LO", 5: "MI", 6: "PL", 7: "VS", 8: "VC", 9: "HI", 10: "LS",
      11: "GE", 12: "LT", 13: "GT", 14: "LE", 15: "AL", 16: "NV"}
CC_NAME = {"eq": "EQ", "ne": "NE", "hs": "HS", "cs": "HS", "lo": "LO", "cc": "LO", "mi": "MI",
           "pl": "PL", "vs": "VS", "vc": "VC", "hi": "HI", "ls": "LS", "ge": "GE", "lt": "LT",
           "gt": "GT", "le": "LE", "al": "AL", "nv": "NV"}
INV = {"EQ": "NE", "NE": "EQ", "HS": "LO", "LO": "HS", "MI": "PL", "PL": "MI", "VS": "VC", "VC": "VS",
       "HI": "LS", "LS": "HI", "GE": "LT", "LT": "GE", "GT": "LE", "LE": "GT", "AL": "NV", "NV": "AL"}


class Unimpl(Exception):
    pass


# ---------------------------------------------------------------- registers

def gpr(name):
    """-> (index or 'zr' or 'sp', bits) for a general register name, else None."""
    if name in ("xzr", "wzr"):
        return "zr", 64 if name[0] == "x" else 32
    if name in ("sp", "wsp"):
        return "sp", 64 if name == "sp" else 32
    if name == "fp":
        return 29, 64
    if name == "lr":
        return 30, 64
    m = re.fullmatch(r"([xw])(\d+)", name)
    if m:
        return int(m.group(2)), 64 if m.group(1) == "x" else 32
    return None


def R(name):
    """C rvalue (uint64_t) of a general register, zero-extended for w registers."""
    i, bits = gpr(name)
    if i == "zr":
        return "0ull"
    base = "c->sp" if i == "sp" else f"c->x[{i}]"
    return base if bits == 64 else f"(uint64_t)(uint32_t){base}"


def W(name, expr):
    i, bits = gpr(name)
    val = f"(uint64_t)({expr})" if bits == 64 else f"(uint64_t)(uint32_t)({expr})"
    if i == "zr":
        return f"(void)({expr});"
    if i == "sp":
        return f"c->sp = {val};"
    return f"c->x[{i}] = {val};"


def bits_of(name):
    return gpr(name)[1]


def UT(bits):
    return "uint32_t" if bits == 32 else "uint64_t"


def ST(bits):
    return "int32_t" if bits == 32 else "int64_t"


def vreg(name):
    """-> (n, kind) for b0/h0/s0/d0/q0/v0."""
    m = re.fullmatch(r"([bhsdqv])(\d+)", name)
    if not m:
        return None
    return int(m.group(2)), m.group(1)


# Functions whose entry calls the host debug hook (src/runtime/hooks.c decodes the arguments).
DEBUG_HOOKS = {
    0x3d2608,  # FieldClass::MoveEventScript(int *frame): event id, line, opcode
    0x3b1bd4,  # FieldClass::LoadMap(int, int, int, int, int, bool)
    0x3afde4,  # FieldClass::SetMapChange(int, int, int, int, int, int, bool, bool)
    0x3be0d0,  # FieldClass::SetMenuNameInput(int, int, int, int)
    0x419010,  # JobsMenuSlidePad::CalcDir(float *): field slide pad state (FFD_HOOKS=pad|all)
    0x3b780c,  # FieldClass::MoveCharaControl(int *chara): player tile position (FFD_HOOKS=pad|all)
}

# Functions the host may answer instead of the game (src/runtime/keys.c): keyboard/gamepad walking gives the
# field slide pad a direction while no finger is on it. `rt_pad_override` returns 1 when it set x0 itself.
HOST_OVERRIDES = {
    0x419010,  # JobsMenuSlidePad::CalcDir(float *magnitude): 1 up, 2 down, 4 left, 8 right
    0x4199bc,  # JobsMenuSlidePad::CalcSubDir(): diagonal sector 10/9/5/6, else 0
}

# Functions the host always gets first (src/runtime/saves.c): `rt_host_replace` returns 1 when it did the call itself
# (x0/x1 set), 0 to let the game's own body run. loadSaveFile's failure path throws a C++ int, which the runtime can't
# unwind; the host reports it the way the game's only catch (in render) and Java's ErrorDialog do.
HOST_REPLACE = {
    0x41a888,  # SoundCtrlClass::ReserveSE(int): the menus' sounds are left out with Menu sounds = Off (src/runtime/rewards_core.c menu_se_off)
    0x37baf0, 0x37bb6c,  # GetUTF8Size / GetUTF8Char(char const*): what is no letter is drawn as "?" (src/runtime/textsafe.c)
    0x3dd804,  # GameClass::LoadMessageData_UTF8: a language pack's strings replace the English column (src/runtime/langpack.c, saves_rt.c)
    # battle reward rates (src/runtime/rewards.c, owner 12-11): the game's reward percentages scaled for one call, then restored
    0x39c4f8,  # BattleClass::AddEnemyDropData(BTLACT&): EXP, Gil, AP of one defeated enemy
    0x39c950,  # BattleClass::AddDropExp(int)
    0x39c9ac,  # BattleClass::AddDropGil(int)
    0x39ca08,  # BattleClass::AddDropAP(int)
    0x389d34,  # BattleClass::DeadBtlCharacter(BTLACT&, bool): Invincible skips it for party members (rewards.c)
    0x3a2904,  # BattleClass::ReflectionDamageOne(BTLACT&): pending HP change applied; Invincible (rewards.c)
    0x38a760,  # BattleClass::AddSlowlyStone(BTLACT&, int): party slow petrify -> stone sets Petrify directly (no KO call); Invincible (rewards.c)
    0x3cf588,  # FieldClass::GetReferenceMap(kind, a, b): (0, 0) = the encounter ratio, scaled by the encounter rate (rewards.c)
    # difficulty (rewards.c, owner 12-12): each returns at once unless Easy / Hard
    0x399ac8,  # BattleClass::InitBtlStatus(): a new battle (the enemy HP scaling is applied once, before its first hit)
    0x3ab008,  # BattleClass::BSC_SetParamValue(param, value): a battle script's max HP for an enemy, scaled after the first hit (Fable N20)
    0x3ab5e8,  # BattleClass::BSC_GetParamValue(BTLACT&, int): 111 = the enemy's steal byte, the steal rate (lootrate.h)
    0x39f1fc,  # BattleClass::SetNormalPhysicAttack(BTLACT&, BTLACT&, bool): one physical hit recorded on the target
    0x39fd44,  # BattleClass::SetNormalMagicAttack(BTLACT&, BTLACT&, bool, bool, int): one ability / magic hit recorded
    0x3a1314,  # BattleClass::SetMagicDamage(BTLACT&, BTLACT&): one ability / magic / item effect applied to the target
    # hold to run (rewards.c run_hook, owner 12-12): return at once unless run is held / Always run
    0x3b780c,  # FieldClass::MoveCharaControl(int*): the player's own walk control
    0x3ba3f0,  # FieldClass::CalcCharaAnimeSpeed(int): the frames of one tile step (halved inside MoveCharaControl while running)
    0x3b8cbc, 0x3b8e74,  # FieldClass::MoveCharaActionOfWalk / OfJump(int *chara): a finished 2-frame step is not re-run (issue #8, B93)
    # crash guards (rewards.c guard_hook, owner 12-12, always on; act only where the game would read through NULL)
    0x3bb03c,  # FieldClass::LoadMapInfo(char*, bool): after it, a layer flag whose array was not allocated is cleared (scenario 4 map 2)
    0x3d292c,  # FieldClass::MoveScript(char*, int*): op 0x5A on an event without a character is skipped (scenario 6 map 625)
    # limited saving in a run (saves_rt.c limit_hook): each returns at once in the normal game and in a run without a limit
    0x3f1c8c,  # GameClass::SaveSuspendData(): Quick Save, or the game's own save on each map
    0x3ad700,  # GameClass::saveData(name, offset, bytes, length): the map's own save goes to a thread (saves.c saves_map_save)
    0x3eddd4,  # GameClass::SaveGameData(int slot): counted
    0x3ee190,  # GameClass::LoadSuspendData(): the title's Resume
    0x3f149c, 0x3dfc50,  # GameClass::GetGameData(char *) / InitGameData(): the map page's visited maps come and go with the save (mapseen.c)
    0x3e7024, 0x3dffac,  # GameClass::AddJp(int, int) / ReadStartData(): the story's job points, a new game's free levels (jobwork.c)
    0x3e1680,  # GameClass::StartSaveScene(int mode): 3 = the title's Resume page
    0x3fc4e8, 0x409e80,  # MenuClass::MenuSelectFunc() / DrawMainMenu(MtxGraphics3D *, int): Save and Quick Save grey
    0x3cfbfc,  # FieldClass::IsSaveEnabled(): "Save anywhere"
    0x3d05fc, 0x3d0624,  # FieldClass::IsSaveMenuEnabled() / IsSaveMenuVisible(): the field's own Save
    0x391168,  # BattleClass::BattleScaduleLose(): the party has fallen
    0x38123c,  # loadSaveFile(const char *name): whole file as a heap copy, or throw 1 / 0x65 / 0xca
    # BGM decode-ahead (src/runtime/oggahead.c): the 1-second stream chunk is decoded in slices over the logic ticks before it is asked for
    0x375e6c,  # MtxOggFileReader::Read(char *buf, int offset, int frames): served from the decoded-ahead buffer when it starts at the reader's position
    0x41a190,  # SoundCtrlClass::Update(): once per logic tick; the next slice is decoded here (registers restored, the body then runs)
    0x375a98,  # MtxOggFileReader::~MtxOggFileReader(): drops the reader's buffer
    0x375b38,  # MtxOggFileReader::Initialize(): drops it
    0x375b98,  # MtxOggFileReader::Release(): drops it
    0x375bcc,  # MtxOggFileReader::Open(MtxBinaryReader *, int): drops it
    0x375dd0,  # MtxOggFileReader::Open(const char *, int): drops it
    0x375f88,  # MtxOggFileReader::Close(): drops it
}

# Functions whose entry always tells the host it ran (src/runtime/padui.c: which widgets are live this tick and who
# drives them, for the gamepad UI). x0 and x30 are as the caller left them.
HOST_OBSERVE = {
    0x4134a4,  # MenuWidget::Update(): x0 = widget, x30 = caller
}

# Enhancement hooks (src/runtime/enhance.c, docs/NOTES.md "Widescreen"): `if (g_enh_on && rt_enhance(c, off)) return;`
# at entry. g_enh_on is 0 unless an enhancement that needs them is on, so by default the game runs as before.
ENHANCE_HOOKS = {
    0x3e9ce4,  # GameClass::DrawBorderWindow(gfx, x, y, w, h, ...): i-mode thick rows keep clear of the frame (owner 12-19)
    0x3e9628,  # GameClass::DrawWindowFrame(gfx, style, x, y, w, h, a, tint): i-mode thick menu style frame rects (owner 12-19)
    0x3bb5e0,  # FieldClass::LoadChipImage(slot, chipset, palette): custom map-sheet variants per map (owner 12-18, v30)
    0x3c5184,  # FieldClass::DrawMessage: F1 Dialog windows Lower (translate) / Large (fit box) (owner 12-18)
    0x3c58b0,  # FieldClass::DrawMessageSelect: the Yes / No list, F1 Dialog windows Large (fit box)
    0x387360,  # BattleClass::TopMessageDraw: F1 Large, drawn in the game's fit box (owner 12-18)
    0x3855cc,  # BattleClass::BattleResultDraw: the same
    0x3b0328,  # FieldClass::SceneDraw(gfx): the field opts in to a wide frame
    0x3c6f58,  # FieldClass::DrawSentence(gfx): the end credits' names in the middle of their half (owner 12-29)
    0x3beb1c,  # FieldClass::DrawMapField(gfx, zoom): the field pass, drawn through a widened viewport at view width W
    0x3be308,  # FieldClass::GetUpdateChipIDOfPosition(layer, col, row): map edges outdoors, the cell clamped to the map (mapedge.h)
    0x3bfed0,  # FieldClass::DrawChara(gfx, chara, matrix): on those maps an actor parked outside the map is not drawn (mapedge.h)
    0x3f4980, 0x3f6124,  # JobsMenuListControl::Draw, JobsMenuItemListControl::Draw: motion smoothing of their scroll (B153 part 2, 12-22)
    0x409c50, 0x407ca8,  # MenuClass::DrawMenu, DrawShop: the page slide and the item window's scroll
    0x3776b8,  # MtxParticleManager::Draw: motion smoothing of the particles (part 4); CTRLUI_HOOKS has it too (inside)
    0x3c9fdc,  # FieldClass::DrawBGLayerAnime: motion smoothing of the drifting layer (part 3)
    0x376a58,  # MtxObjCtrl::Draw(gfx): field zoom-out: screen-coordinate event effects (title cards) drawn at unit scale
    0x36cd44,  # MtxEfcCtrl::Draw(gfx, matrix): the same effects' visuals (DrawMapAll)
    0x372c4c,  # MtxGraphics3D::FillRect(x, y, w, h): the full-screen fades/flashes/wipes cover the wide picture
    0x372d44,  # MtxGraphics3D::FillRect(x, y, w, h, colours)
    0x370d70,  # MtxGraphics3D::SetFixViewPort(): MainScene::Paint's pillar art follows; always dropped (no g_enh_on test, owner 12-10)
    0x403140,  # MenuClass::MoveSlide(): the party-member page swipe travels one wide-canvas page (multiple of 160) instead of 640
    0x386d64,  # BattleClass::DrawBtlBg(): the background gets one mirrored copy beside each edge (gen 14 step 3)
    0x384fd8,  # BattleClass::BattleSceneDraw(): marks "in battle" for the window bleed
    0x3f3a04,  # GameClass::DrawBtlIconAnime(gfx, anim, frame, x, y, flip, a): anim 1 = the turn marker, drawn above the head (BACKLOG #10)
    0x3e1998,  # GameClass::DrawWindow(gfx, x, y, w, h, a): battle windows touching a screen edge bleed to the wide edge
    0x41b244,  # SpriteClass::BoxFSet(x, y, w, h, ...): the battle transition bars / error box bleed the same way
    0x382470,  # BattleClass::BattleSceneInit(): its command widget (bottom-right panel, menu button) is anchored to the right edge
    0x393e9c,  # BattleClass::SetBtlPlayerCommand(): the party command list is anchored to the right edge
    0x396ee4,  # BattleClass::InitTargetCursor(int): target list + Back (+dx) and the side-switch pill (-dx) use the screen edges (touch mode)
    0x413988,  # MenuWidget::AddItem(item): applies that anchor (+dx on the item's x, +0x28)
    0x37f984,  # MtxTouchPanel::SetTouchRect(x, y, w, h, prio): the battle's literal hit rects follow the moved pane
    0x3fa330,  # MenuClass::SetWorldMapParam(): the world map's right panel widgets (anchored by AddItem)
    0x411810,  # MenuClass::CreateWorldMapPlaceList(): place list + scrollbar + Back (the same group)
    0x409e80,  # MenuClass::DrawMainMenu(): layout ids 0x24..0x31 patched only inside (scoped)
    0x3ef3f0,  # DrawMemberInfo: the member-row records 1..0x16 spread in the main menu while the command window is sized (enhance.c)
    0x3f7c84,  # MenuClass::InitMenuItemCtrl(): the same scope
    0x3ca910,  # FieldClass::DrawMoneyWindow(): marks the call (no FillRect edge bleed)
    0x3c97dc,  # FieldClass::DrawFar(gfx): the far background (airship sky) as mirrored copies over the whole wide / tall view (ORCH 12-11)
    0x3caf38,  # FieldClass::DrawMiniMap(): one translate (+dx right / -dx left corner) around the whole minimap
    0x3d5c54,  # FieldClass::AddScriptButton(): its y argument -dy for top-strip buttons (Disembark / Map pills at the top edge, owner 12-11)
    0x3af8e4,  # FieldClass::FieldSceneInit(): the field menu buttons (anchored) and the slide pad (widened)
    0x392344,  # BattleClass::StartBattleMenuSkill(bool, bool): order B, its lists sit dy lower (battle UI flush with the bottom edge)
    0x392f60,  # BattleClass::StartBattleMenuEquipChange(int, bool): the same
    0x4138e4,  # MenuWidget::Draw(gfx): order B, undoes BattleDraw's dy translate for widgets (their items moved at AddItem)
    0x3e82a0,  # GameClass::DrawLayoutData(gfx, id, dx, dy): the record id for the text fit (textfit.c)
    0x37eb1c,  # MtxTexture::LoadTextureFromICPFile(tex, name, fm): Pixel mode's upload tag (src/runtime/pixpack.c)
}

# Dimensional Job Fiesta (src/runtime/fourjob_hook.c): `if (g_fj_on && rt_fourjob(c, off)) return;` at entry, only while a run is played.
FOURJOB_HOOKS = {
    0x3f907c,  # MenuClass::CreateJobList(MEMBER_STATUS *)
    0x3fcc5c,  # MenuClass::JobFunc(): the switch to the other side's jobs
    0x3e51ac,  # GameClass::CreateMemberMenuCommand(MEMBER_STATUS &): the Magic page
}

# The pictures of a job worn by a hero of the other side (src/runtime/jobart.c): always on, a save slot can show such a hero with every setting off.
JOBART_HOOKS = {
    0x3f3544,  # GameClass::LoadCharaImage(slot, image, palette, strip): which picture is wanted
    0x37eb1c,  # MtxTexture::LoadTextureFromICPFile(tex, name, fm): after Pixel mode's tag above
}

# Motion smoothing (src/runtime/interp.c, docs/decomp/ENHANCE.md section 3): `if (g_interp_on) rt_interp(c, off);` at entry, observe only.
INTERP_HOOKS = {
    0x41b50c,  # Java_..._MainActivity_render: a new render() call
    0x3adc20,  # App::run: this render runs a logic step
    0x3b780c,  # FieldClass::MoveCharaControl(field, int *chara): the controlled chara
    0x3f69bc,  # MainScene::Paint: draw (step 1: log)
    0x3b1bd4,  # FieldClass::LoadMap: a new map, the blend history restarts
    0x3b0328,  # FieldClass::SceneDraw(field, gfx): the field is drawn this render: snapshot, then the blended values for the draw
    0x384fd8,  # BattleClass::BattleSceneDraw(battle, gfx): battle sprites (interp_more.c, v0.5.0 M)
    0x3c5f60,  # FieldClass::DrawFade(field, gfx, int *fade): the fade counter at 16x (interp_more_ratio)
    0x387204,  # BattleClass::ScreenEffectDraw(.., .., ScreenEffect *): the battle fades / flashes at 16x
}

# Instruction-level hooks: `if (g_enh_on) rt_enhance_pre(c, addr);` just before the instruction (registers may be edited).
ENHANCE_PRE = {
    0x3d5020, 0x3d54dc, 0x3d5804,  # MoveScript EFFECT: a screen position = x + (view width s1 - 640) / 2, y + (view height s3 - 384) / 2: always the original view (chapter cards, 12-23)
    0x3c4af8,  # StartMessageSelect: the list y (s8) for a bottom message: F1 Dialog windows Lower (owner 12-18)
    0x38543c,  # BattleDraw: after BattleScaduleWinDraw: F1 Large's UI span ends (gl1_set_fitbox, owner 12-18)
    0x385170,  # BattleSceneDraw: the pause box after its dark fill: F1 Large (off when BattleSceneDraw returns)
    0x37eb98,  # MtxTexture::LoadTextureFromICPFile: after LoadTextureFromICPBuffer (x20 = the texture): Pixel mode's monster size override (pixpack.c)
    0x3c068c, 0x3c06f0,  # FieldClass::DrawChara: SetScissor(gfx, 0, y, 640, h) around the split draw (a chara in deep snow / grass): the wide view's width (owner 12-15)
    0x3ac788, 0x3ac7ec,  # JobsMenuButton::Draw: bl DrawString / DrawStringMultiLine (the label): text fit (textfit.c, owner 12-13)
    0x3ac78c, 0x3ac7f0,  # JobsMenuButton::Draw: after them: fit off
    0x3e8500, 0x3e8504, 0x3e8728, 0x3e872c,  # DrawLayoutData: the other record string calls (types 5 / 12; multi-line), and after them
    0x3e8600, 0x3e8604,  # DrawLayoutData: bl DrawString of a type 1 / 4 record (the Save / Load place name), and after it
    0x3f4ed0, 0x3f4edc, 0x3f4ed4, 0x3f4ee0,  # JobsMenuListControl::Draw: bl DrawStringMultiLine / DrawString of a cell's label, and after them
    0x40a5d8, 0x40a5dc,  # MenuClass::DrawMainMenu: bl MtxGraphics3D::DrawString of the location box's place name, and after it
    0x40d8a4, 0x40d8a8,  # MenuClass::DrawMagic: bl DrawString of the command-ability (category) list, and after it
    0x3c46a4,  # FieldClass::SetMessage: the wrap width (396, or -1 for ja / ko) and the text for CalcStrLineCount: the wide box (BACKLOG #1 field)
    0x3c46f0,  # SetMessage: after GetMessageName (x0): TEST FFD_TEST_FMSG_FILE speaker
    0x3c4718,  # SetMessage: bl CreateStrParseMessage: the same reflowed text
    0x3c471c,  # SetMessage: the lines made: CJK line starts
    0x3c5434,  # DrawMessageText: DrawWindow(x + 80, w 480): the wide box
    0x3c548c,  # DrawMessageText: the clip (x + 82, w 476)
    0x3c556c,  # DrawMessageText: centred / right lines: the width 396 / 397
    0x3c5614,  # DrawMessageText: the same for the typing line
    0x3c5590,  # DrawMessageText: DrawString x (122 + align): from the wide box's left
    0x3c563c,  # DrawMessageText: the typing line's x
    0x3c5680,  # DrawMessageText: strncpy_chk into the 128-byte buffer: into a 1 KiB one (a long CJK line on a wide box)
    0x3c568c,  # DrawMessageText: DrawString(the typed part): the same 1 KiB buffer
    0x3c535c,  # DrawMessageName: DrawWindow x (x + 80): the wide box's left
    0x3c5398,  # DrawMessageName: DrawString x
    0x3c539c,  # #16: after DrawMessageName's DrawString: the drawn-width centring off
    0x3c527c,  # DrawMessage: DrawIcon(down arrow) x 544.0: the wide box's right
    0x3c57d4,  # DrawMessageIcon: the same arrow (x + 544)
    0x3c4abc,  # StartMessageSelect: the Yes / No list x (max(8, 600 - w)): + dx, beside the wide box's right end
    0x3c5818,  # DrawMessageWindow: DrawWindow(x + 80, w 480): the wide box
    0x397c48,  # StartBottomMessage(battle, str) entry: wide text (BACKLOG #1, textwrap.c): x1 = the reflowed copy of the hand-broken string
    0x397d24,  # StartBottomMessage: bl CalcStrLineCount(font, .., str, w3 = -1): w3 = the box's text width
    0x397d50,  # StartBottomMessage: bl CreateStrParseMessage(font, .., str, w3 = -1, x4 = lines): the same width (they must agree)
    0x397d54,  # StartBottomMessage: after CreateStrParseMessage: CJK line-start rules on the lines (textwrap.c tw_kinsoku)
    0x38757c,  # BottomMsgDraw: the 4 line draws at x w3 = 120: x from the wide box's left edge
    0x3875b4,
    0x3875ec,
    0x387624,
    0x3876b8,  # BottomMsgDraw: DrawIcon(0x95 = the down arrow, s0 = 580.0): + dx, to the wide box's right corner
    0x38540c,  # BattleDraw: before BottomMsgDraw: order B, push + translate by dy (the battle UI flush with the bottom edge)
    0x385548,  # BattleDraw: before the window block (party / enemy / target mode / skill info / BattleMenuDraw): the same
    0x385418,  # BattleDraw: the paths join before MenuWidget::Draw: pop
    0x385424,  # BattleDraw: after the drawer's MenuWidget::Draw: the canvas clip back to the screen (16:9 cap)
    0x384304,  # BattleMain: str s0, [x8, #0x28] = the bottom-right panel x (586.0 closed / 480.0 open): + dx
    0x384840,  # BattleMain: the same store in the tap branch
    0x4135a8,  # MenuWidget::Update: IsPointIn(touch, 0, 0, 640, 384) press-start test: widen to the wide canvas
    0x384018,  # InitBtl: the inlined battle bg load, snprintf(.., id w3, variant w4): test override FFD_TEST_BTLBG=id:variant (comparison shots)
    0x37fb84,  # MtxTouchPanel::GetHitTouchRectID hit exit: test log only (FFD_ENH_LOG: touch, rect, id)
    0x37fc94,  # MtxTouchPanel::GetHitStartTouchRectID hit exit: the same log
    0x3c29bc,  # SetTriggerKeyPush card hit test y: fmadd s0 = (v / H) * 384 + s11: under a taller view (H > 384) maps v - (H - 384) / 2
    0x40f6f0,  # DrawWorldMap: SetScissor x (w1) of the left pane - dx
    0x40f6f8,  # DrawWorldMap: PushMatrix + Translate(-dx): the pane's draws (until the scissor reset)
    0x40fc54,  # DrawWorldMap: PopMatrix before the scissor reset
    0x402314,  # ExecWorldMap: GetPosition results (s0 = touch x) + dx (pane coordinates)
    0x402554,
    0x402564,
    0x4021bc,  # ExecWorldMap: touch move / start position reads
    0x402340,
    0x402518,
    0x402528,
    0x40fc64,  # DrawWorldMap: DrawWindow x of the right panel frame (388) + dx
    0x40fda8,  # DrawPlayerIconList: strip x (w26) + dx
    0x403408,  # CalcPlayerIconTapIndex: SetTouchRect x (s0) + dx
    0x3e8334,  # GameClass::DrawLayoutData: add w19, w15 (record x, read as UNSIGNED 16 bit), w3: sign-extend it (patched records may be < 0)
    0x406624,  # MenuClass::AddWidget: str w22 = the widget table x: flagged (drawn) buttons go to the nearest edge
    0x419368,  # JobsMenuSlidePad::Update: centre clamp 658 -> item width + 18
    0x3ca79c,  # FieldClass::DrawTimer: window x (w21) at the right edge + dx (share of dx while it slides in)
    0x3ca9f8,  # FieldClass::DrawMoneyWindow: DrawWindow x 0x28 - dx
    0x3caa40,  # FieldClass::DrawMoneyWindow: DrawString x - dx
    0x3c2974,  # FieldClass::SetTriggerKeyPush card hit test: the 640/W squeeze (fdiv by W) is removed ...
    0x39b4b8,  # SetBtlEnemyParam: str d0,[x26] = the enemy base (sprite centre): computes s (enemies further left in widescreen, B37); moves nothing
    0x383fe8,  # InitBtl: after bl InitBtlStatus (back attack final, B38): enemy bases - s unless back attack
    0x38e518,  # BattleScriptExec opcode 0x50 mode 3 (absolute move): enemy battler x (w23) - s
    0x38c790,  # BattleScriptExec opcode 0x53 mode 2 (absolute base): enemy battler x (w22) - s
    0x397934,  # DrawTargetCursor: after mov w0,#6 (the hand's left clamp): 6 - s
    0x3c297c,  # ... and the card x measured in the touch space (- (W - 640) / 2)
    0x3c8b84,  # FieldClass::GetScrollPosX: cmp w9, #1: the scroll limit from the exact view width (w19 = map px - W), not whole tiles (ORCH 12-13)
    0x3c8d00,  # FieldClass::GetScrollPosY: the same for the view height
    0x3c8ba8,  # FieldClass::GetScrollPosX: a fixed layer (rate 0) returns slack * 16 (w0): half the exact slack instead
    0x3c8d24,  # FieldClass::GetScrollPosY: the same
}

# Level cap (src/runtime/rewards.h, owner v0.1.1): text patches of single instructions, always on. The member's level index byte
# (MEMBER_STATUS+0x114 = GameClass+0x1a294 + 0x4c4 * i) is read unsigned instead of signed (the same for LV1..128), and the level loops'
# last index 0x62 (LV99) is g_lv_bound (0x62 unless the cap is raised). Each (old, new) must occur in the instruction's C.
_U = [("(int8_t)", "(uint8_t)")]
_B = [("0x62ull", "(uint64_t)g_lv_bound")]
_H = [("0x270full", "(uint32_t)g_hp_ceiling")]
_M = [("0x3e7ull", "(uint32_t)g_mp_ceiling")]
LEVEL_PATCH = {
    0x396080: _U,  # BattleClass::SetMemberStatus: level + 1 into the battler (BTLACT+0x28, int)
    0x3cc840: _U,  # FieldClass::GetCharaData: level + 1 (script value)
    0x3ce4b8: _U,  # FieldClass::GetReferenceChara: the same
    0x3d5154: _U,  # FieldClass::MoveScript: SetLV(member, level + 1 + n) (script level up)
    0x3d5c44: _U,  # FieldClass::SetMemberLevel: the same
    0x3e34f8: _U,  # GameClass::SetLV: the current index
    0x3e3510: _U,  # GameClass::SetLV: sxtb of the new index (table offset)
    0x3e4074: _U,  # GameClass::SetMemberEquipStatus
    0x3e672c: _U,  # GameClass::CalcViewAtc
    0x3e68f0: _U,  # GameClass::LevelUp: the index before
    0x3e7c30: _U,  # GameClass::GetUserMemberString: the level shown
    0x3e7cc0: _U,  # GameClass::GetUserMemberString: the EXP-to-next test
    0x3e7ee0: _U,  # GameClass::GetUserMemberString
    0x4044f4: _U,  # MenuClass::UseMagic
    0x3e1014: _B,  # GameClass::SetJobStatus: the level from EXP (loop end)
    0x3e3bbc: _B,  # GameClass::GetLevel(member)
    0x3e6814: _B,  # GameClass::GetLevel(index)
    0x3e68cc: [("0x62ull", "(uint64_t)g_lv_bound")],  # GameClass::LevelUp: the level from EXP
    0x3e6990: [("0x62ull", "(uint32_t)g_lv_bound")],  # GameClass::AddExp: the clamp index (threshold(bound) = the cap's EXP)
    0x3e7cc4: [("0x61ull", "(uint32_t)(g_lv_bound - 1)")],  # GameClass::GetUserMemberString: below the cap: EXP to next, else the at-cap text
    # party max HP / MP ceiling (rewards.h, owner v0.1.1; docs/decomp/HPCAP-B52.md section 3): 9999 / 999 unless the level cap is raised
    0x3f033c: _U,  # GameClass::ReadMemberData: current HP high byte (save u16 BE), unsigned (the same below 32768)
    0x3f0358: _U,  # GameClass::ReadMemberData: current MP high byte
    0x3e12f8: _M, 0x3e1304: _H,  # GameClass::SetJobStatus: max MP 999 / max HP 9999 clamps
    0x3e4a00: _H, 0x3e4a10: _M,  # GameClass::SetMemberEquipStatus: the final max HP / MP clamps
    0x4040d8: [("0x270eull", "(uint32_t)(g_hp_ceiling - 1)")],  # MenuClass::ItemEffect: a max-up item is refused at max HP >= 9999
    0x404140: [("0x3e6ull", "(uint32_t)(g_mp_ceiling - 1)")],   # ... and at max MP >= 999
    0x404664: _H, 0x404678: _M, 0x404724: _H,  # MenuClass::ItemEffect / UseMagic full heals: AddHitPoint(9999) / AddMagicPoint(999)
    0x3d30e8: _H, 0x3d30f8: _M, 0x3d5218: _H, 0x3d5264: _M,  # FieldClass::MoveScript RECOVER op 0x13: one member / the whole party
}
# Always-on instruction hooks: `rt_level_pre(c, addr);` just before the instruction (src/runtime/rewards.c).
LEVEL_PRE = {
    0x3dd240,  # GameClass::LoadBootData: after the level table copy (x25 + 0x7420 = GameClass+0x213f8) and Java setupLevelTbl: the extended copy
    0x3e350c,  # GameClass::SetLV: after max(0, n - 1): with a raised cap the new index is clamped to the cap (script level-ups past it)
    0x3a1470, 0x3a1480, 0x3a1494, 0x3a1498,  # BattleClass::SetMagicDamage full-heal specials (+0xc8 = 9999 / +0xd0 = 999): the target's max when above
    0x384fb4,  # BattleClass::EndBattle: its last step, w1 = the mode after the battle, x21 = the battle + 0x7d78 (rewards.h, battle_ended)
    0x39c6bc,  # BattleClass::AddEnemyDropData: cmp w23 (the chance), w0 (the roll): the drop rate (lootrate.h)
    0x3e69e8,  # GameClass::AddExp: bl min(exp + n, threshold): the threshold w1 raised to the EXP before, so a lower cap never lowers it
}
# Backlog #2 (B53, 12-13): always-on instruction hooks `rt_saveui_pre(c, addr);` (src/runtime/cmdlay.c): the save / load confirm page's
# member-list down arrow is drawn 8 units lower, only inside DrawSaveSlotInfo's list draw.
SAVEUI_PRE = {
    0x3ee8bc,  # GameClass::DrawSaveSlotInfo: bl MenuWidget::Draw (the member list): the flag on
    0x3ee8c0,  # the instruction after it: the flag off
    0x3f6460,  # JobsMenuItemListControl::Draw: bl DrawIcon of the down arrow (flags 0x22), y in s1
}

# Owner 12-14: always-on instruction hooks `rt_title_pre(c, addr);` (src/runtime/enhance.c): the title's cloud icon (dead Square Enix cloud
# save transfer) is not drawn and cannot be tapped, in every look.
# Motion smoothing, instruction-level (interp.c rt_interp_pre, v0.5.0 M): `if (g_interp_on) rt_interp_pre(c, addr);` just before the instruction
INTERP_PRE = {
    0x386dcc,  # DrawBtlBg: fmul s0 = (float)(10 - intro ctr) * .25: s0 from the blended counter (battle intro zoom)
    0x386e18,  # DrawBtlBg: add w1 = ctr*128/10 + 0x80 (bg alpha): w8 from the blended counter
    0x385054,  # BattleSceneDraw: bl MATH_MIN(255, w1 = (10 - ctr)*255/10) (the white overlay alpha): w1 from the blended counter
    0x3b57d4, 0x3b580c, 0x3b5814,  # B107 Set3DMode: after scvtf of zoom (s0), tilt (s1), look chara z (s11): the unrounded blends
    0x3bf22c, 0x3bf3fc,  # issue 30: DrawMapChips: after scvtf of the scroll y (s2; w2 = the layer) and x (s0; x11 = the layer): the exact scroll
    0x3c038c, 0x3c03b0,  # issue 30: DrawChara (the inner one): after scvtf of the screen x (s8) and y (s9); x2 = the chara record: the exact place
    0x3c0484, 0x3c045c,  # issue 30: .. after scvtf of the y offset for the shadow (s0) and of the height in the 3D view (s10); x23 = the record
}

TITLE_PRE = {
    0x3dbe7c,  # TitleSceneDraw: DrawImage(cloud.png, 572, 4, 64, 64): x (s0) off screen
    0x3daf30,  # GameClass::TitleScene: the icon's tap test 572 < x: the bound (s2) out of reach
    0x3adb94,  # App::initFont (the window's size changed: a new font), its end: MtxGraphics3D's current font is the freed one until the next SetFont
    0x3e0ba8,  # SetTitleSceneSelectMode: the entry's JobsMenuButton: "Dimensional Rifts" among them in every look, the rect in the controller look (ctrlui_w.c)
}

# Controller-UI hooks (src/runtime/ctrlui_hooks.c, docs/NOTES.md "Controller UI step 2a"): gated by g_cui_on (controller_ui != off), not by
# g_enh_on, so they work with widescreen off; the default build path is one extra int test per call.
CTRLUI_HOOKS = {
    0x4187e4,  # #11 P4: JobsMenuScrollBar::Draw: not drawn in a battle (the skill / item list shows its own scroll arrows)
    0x3ac178,  # JobsMenuButton::Draw(item, gfx): the field Menu / Save buttons are not drawn (hit test stays)
    0x419458,  # JobsMenuSlidePad::Draw(item, gfx): the field slide pad is not drawn
    0x4138e4,  # MenuWidget::Draw(widget, gfx): step 2c, BattleClass+0x6e38 (the slide-out AUTO / PAUSE / ESCAPE drawer + the AUTO pill) is not drawn
    0x3ae7fc,  # walk W1: JobsMenuMemberInfoItem::Draw: in the member pick the row hand follows the pad's member (+0x38)
    0x40f06c, 0x40fcc0,  # walk W7: MenuClass::DrawLR (header edge arrows) and DrawPlayerIconList (portrait tabs) not drawn (LB / RB switch members)
    0x40ffa4,  # owner 12-26 (scroll arrows): MenuClass::DrawScrollCursor: the Job page's two jobs: at the right edge
    0x388740,  # issue #16: BattleClass::BattleMenuDraw: then the Row / Defend side window (padui side_keys)
    0x3921f8,  # issue #16 (owner 12-21): BattleClass::CheckBattleMenuCommand: in the controller look Defend / Row leave the command list (Left / Right)
    0x37ba38, 0x3776b8, 0x386f3c, 0x3f3a04, 0x397850,  # owner 12-08: in a battle the fighters (MtxSpriteManager::Draw), particles, status icons, turn marker (DrawBtlIconAnime) and target hand (DrawTargetCursor) are drawn band_up() higher
}
CTRLUI_PRE = {
    0x3e1a8c, 0x3e1ac0,  # #11 P1: GameClass::DrawWindow's two gradient FillRects: the window colour (window_color) in the controller look
    0x3ea19c, 0x3ea1c4,  # #11 P1: GameClass::DrawMenuBG's two half FillRects: the window colour, dim
    0x38886c,  # #11 (owner 12-13): BattleMenuDraw's skill / item list window DrawWindow(0, 56, 640, 216): into the band with the list
    0x38827c, 0x3882b4, 0x3882e8, 0x388330, 0x387a64, 0x387a9c, 0x387ad0, 0x387b18,  # party rows: HP / MP columns + labels + MP max (owner 12-13 night)
    0x39b700, 0x399f8c, 0x39a138, 0x391e08, 0x3a7904, 0x3a7b10, 0x390b64, 0x3a3c24, 0x3a3c2c, 0x3a591c, 0x3a5924, 0x3a60a0, 0x3a60a8, 0x3a5448, 0x3a4fcc,  # party x shift (owner 12-14, B61)
    0x3ae904, 0x3ae908, 0x3ef774, 0x3ae9a8, 0x3ae9c0,  # #16 (M, owner 12-15): member-portrait lists at hand spacing A
    0x40e920,  # portraits (M, owner's job for 0.9.3): DrawStatus's DrawLayoutData of record 0xd4, the member's figure at the page's top left
    0x40ae94, 0x40aec4, 0x40af04, 0x40ae48, 0x40ae0c, 0x40af40,  # portraits: DrawJob's grid: a job's level (n, "/", most, "--/--", the mastered icon) and the hand
    0x3fd490, 0x3fd4dc, 0x3fd594,  # portraits: JobFunc's Up / Down in the grid (rows of seven)
    0x3f7188, 0x3fd42c,  # portraits: the job list was made (the page opens; another hero): the hand on the hero's job
    # portraits: the Ability page (abilpage.c): MoveWidget and its ret; AbilityFunc's MenuKeySelect call for the list, its answer, the scroll to it;
    # DrawAbility's windows, slots, hands, list loop and texts; DrawMemberInfoSub's figure and ailment signs
    0x3fa9d4, 0x3fadfc, 0x3fdf2c, 0x3fdf38, 0x3fdf78, 0x40b85c, 0x40b8c8, 0x40b904, 0x40b934, 0x40b98c, 0x40b9a0, 0x40bb70, 0x40bb0c, 0x40bbbc, 0x40bb28,
    0x40bc14, 0x40bde0, 0x40bf40, 0x40c000, 0x40c028, 0x3efa90, 0x3efb28,
    # portraits: the Equipment page (equippage.c): DrawEquip's DrawWidget, name / job / figure, stats, slots, hands, arrows and new values, the list's counts and names
    0x40dc14, 0x40dc7c, 0x40dcb0, 0x40df40, 0x40dec4, 0x40def4, 0x40e014, 0x40e10c, 0x40e24c, 0x40e25c, 0x40e29c, 0x40e46c, 0x40e48c, 0x40e490,
    # portraits: the Magic page (magicpage.c): DrawMagic's DrawWidget, its two tests of the page's state, the spells' second window, after a name, the kinds' view, the help
    # text; MagicFunc's Left / Right / X while a spell's target is picked; DrawMagicHelp's strings; DrawMemberInfoSub2's figure and ailment signs (the other places of DrawMagic are listed below)
    0x3ff6cc, 0x40d028, 0x40d034, 0x40d0fc, 0x40d338, 0x40d3bc, 0x40d710, 0x40da68, 0x410d8c, 0x410ef0, 0x410e70, 0x410e98, 0x410f68, 0x410f90, 0x410fb0, 0x3efdcc, 0x3efe64,
    0x40b260,  # portraits: DrawJob's SetScissor around the picked job's abilities
    0x40a94c,  # portraits: DrawJob's DrawLayoutData of record 0x58, the member's figure in the page's top strip
    0x3ef7e4,  # portraits: DrawMemberInfo's ailment signs (bl MtxAnmData::DrawUVData, one per set bit): one at a time at the row layout's place
    0x3ae0d8, 0x3ae0dc, 0x3ae1a8, 0x3ae288, 0x3ae1ec, 0x3ae2f0, 0x3ade50,  # #16 (M, B5 owner): equip header groups swapped + centred; touch by half
    0x3887d4, 0x3887f8,  # issue #24 (owner 12-24): the equipment change's two windows (header, list): into the band, as the item list
    0x3887fc,  # #16 (M, B5): BattleMenuDraw's inlined equip-change draw after its two windows: the header / list items move with the window
    0x387450, 0x38749c,  # #16 (M, B6): the banner's DrawIcon / DrawString: icon + name centred on the window by the drawn width
    0x3873b0, 0x3874a0,  # FF6PR layout: the action-name banner's DrawWindow, sized to its text; finding 9: its text centred (translate popped after the name)
    0x387ec0, 0x387ef8, 0x387f30,  # FF6PR layout (owner 12-13 night): DrawSkillInfoWindow's description as a one-line help window
    0x385580, 0x385584,  # #11 (owner 12-13): BattleSceneDraw's DrawSkillInfoWindow call: translated to the top (the skill / item list is in the band)
    0x3ae044, 0x3ae098,  # finding 10 (v0.1.5): battle equip change: the R-Hand / L-Hand label panels off, the other hand's tab dim
    0x3b5e38, 0x3b5ebc, 0x3b5ec0,  # finding 12: the chapter prompt (DrawConnectCertify): choice list pitch / window, message centred
    0x388930, 0x388958, 0x388ac8, 0x388af4, 0x388b24, 0x388b54, 0x388b8c, 0x388bfc, 0x388988, 0x3889f0, 0x388a60,  # finding 15: the battle results windows (one centred group, sized to their rows)
    0x40fc78, 0x3f5118,  # B69: DrawWorldMap's right panel windows; the place list's down arrow below its rows
    0x3f4db0, 0x3f5018, 0x387c00, 0x387c7c, 0x387cb8,  # v0.1.5 (owner 12-14): band list header label noted + the hand moved next to it; help windows at the band width; no MP line for items
    0x3e9d60,  # #11 P3: DrawBorderWindow's mode test: mode 0 (frame only), no highlight slab under the hand
    0x387f48, 0x387ffc, 0x388648, 0x38778c, 0x3877dc, 0x387898, 0x387bbc, 0x38869c, 0x3886a0, 0x388700, 0x388724,  # fix 5 step 1: the battle bottom band (party / enemy windows, ctrlui_hooks.c)
    0x394034, 0x3940c4, 0x3971e8, 0x3f4980, 0x37f984, 0x38555c, 0x3f50b8, 0x3f5118, 0x388368, 0x3884e4, 0x388520, 0x3885bc, 0x388614, 0x388048, 0x38804c, 0x387b30, 0x387b34, 0x38781c, 0x387820,  # (the last six: the party rows' status icons) fix 5 step 3: enemy window in target select, arrows, gauge pad; step 2: dock the command / target list into band slot 3 (ctrlui_hooks.c dock_list), list frame no bleed, touch rects
    # step 4b: frameless list rows (Item, Ability, Magic, Equip, Help) + the Item mode pill frames / hand moved off screen
    0x40c51c, 0x40bb5c, 0x40d208, 0x40d7f0, 0x40dda0, 0x40e6ac, 0x405c4c, 0x405cb0, 0x3ae07c, 0x4103e0, 0x4105a8, 0x40c268, 0x40c2f8, 0x40c390, 0x40c1b4, 0x40c1cc,
    0x3ac854, 0x3ae9f0, 0x417278,  # step 4b: the row hand of the config page (JobsMenuButton / row container / widget DrawCursor), hidden there
    0x3f4f8c,  # step 3: JobsMenuListControl::Draw at the `+0xb1` hand test: the list holding padui's focus draws the game hand at the focused cell
    0x3d8c70,  # step 3: MainDraw after DialogDraw: the game hand (DrawMoveCursor) at padui's focused item on touch-only screens
    0x3c5854,  # step 2d: MoveMessageSelect after MenuWidget::Update (x20 = widget): the pending B result (last row) is written (padui_select_apply)
    0x3dbe7c,  # TitleSceneDraw: the cloud icon DrawImage x (s0): moved off screen
    0x40a310,  # step 6i: formation help (sysmsg 35) DrawStringMultiLine y (w3): moved off screen
    0x401d8c,  # step 6i: NameInputFunc state 0, after the touch-active byte load: one fake touch per entry (w8 = 1)
    0x3dbd20,  # TitleSceneDraw: the "TOUCH TO START" drawString y (w3): moved off screen
    # W #11 part 2 (src/runtime/ctrlui_w.c): P7 compact title
    0x3e0bbc,  # SetTitleSceneSelectMode: the entry's label colour (0x3e0ba8: TITLE_PRE)
    0x3db8f4, 0x3dc000,  # TitleSceneDraw entry / ret: the logo position held centred and lifted
    0x3db9c4,  # TitleSceneDraw: the full-screen fill stays black
    0x3dbd4c,  # TitleSceneDraw: MenuWidget::Draw of the title menu: the window behind it
    0x3db9e4, 0x3db9e8,  # 0.9.2 TitleSceneDraw: the logo's MtxEfcCtrl::Draw and after it: a little smaller above the compact menu
    0x3dbad8, 0x3dbbb4, 0x3dbc14, 0x3dbc18,  # 0.9.2: the copyright plate's first FillRect, its (C) image, its drawString and after it: the words in the plate's middle
    0x3dbddc,  # 0.9.2: the title menu's hand (DrawUVData): inside the compact window's frame
    # W #11 P2: menu list row pitch (s_ListRowCountAdj, B58) set inside MenuClass::ResetWidget / DrawAbility / DrawItem / DrawMagic / DrawEquip
    0x3fae04, 0x40b7c4, 0x40c080, 0x40cf48, 0x40db44,  # entries
    0x3fc0cc, 0x40c078, 0x40ce10, 0x40ce34, 0x40db40, 0x40e7cc,  # exits (ret / tail b)
    0x4062a8,  # MenuClass::DrawWidget's DrawScrollBar call: small arrows instead of the drag bar on those pages
    0x3ef4c0,  # GameClass::DrawMemberInfo's mode test (cbz w24): the HP / MP block always on the controller-look main-menu rows (v0.1.5)
    0x3ef6b8,  # its join after the HP / MP and JLV / AP blocks: the JLV / AP records drawn too
    0x3e88c8,  # GameClass::DrawStringMultiLine after the block measure (w19 = y, [sp] = height): the save scene's confirm centred (finding 8)
    0x3e8900, 0x3e8904,  # its per-line DrawString and after it: each line's glyphs centred by the renderer (finding 8b)
    0x409a20,  # DrawItemDetail's DrawWindow: x / w = the list it covers (B75)
    0x3e8400,  # DrawLayoutData's DrawWindow(gfx, x w2, y, w w4, h): a window ending at 639 ends at 640 (#16 U1, main menu)
    0x40db14, 0x40db18, 0x407fc4, 0x407fc8,  # DrawMagic's title / DrawShopBg's shop name DrawString and after: in the title window (finding 14)
    0x3ac788, 0x3ac78c,  # JobsMenuButton::Draw's label DrawString and after it: the popup's Yes / No centred by drawn width (finding 18)
    0x3dc124, 0x3dc180, 0x3dc1a0, 0x3dc1a4,  # DialogDraw's window, title, message and after it: the Yes / No popup fitted to its text (finding 18b, N1)
    0x3dc20c,  # 0.9.3: DialogDraw's arrow (DrawUVData): in the corner of the fitted message window
    # second pass: shop buy list (DrawShopItemBuy): entry, the row loop's cmp / top, the row draws (DrawString, DrawIcon, DrawValueString, DrawCursor)
    0x408768, 0x4088b0, 0x4088b8, 0x4089b0, 0x4089e0, 0x408a00, 0x408a2c,
    # shop sell list (DrawShopItemSeal): entry, the cell loop's cmp, the row draws (DrawIcon, DrawString, DrawValueString, DrawCursor)
    0x409214, 0x4092e8, 0x409454, 0x4094b0, 0x4094d4, 0x40950c,
    # Help's column list (DrawHelpColumn): entry, the row loop's cmp / top, the row text (0x405c8c; 0x405cb0 = the row mark is already above)
    0x405abc, 0x405bd4, 0x405bdc, 0x405c8c,
    # step 2b (docs/NOTES.md "Controller UI step 2b"): MenuClass::DrawWidget 0x405ed8 table pills whose function the pad reaches
    # (padui_pill_hidden), x26 = the table entry; each draw is moved off screen
    0x40619c,  # DrawWidget: the DrawButton frame call (w2 = x)
    0x405f7c,  # DrawWidget: the DrawIcon call (s0 = x)
    0x406000,  # DrawWidget: the label drawString call (w3 = x)
    0x406004,  # after it: the save Yes / No label's drawn width (finding 8b)
    0x40e6f0, 0x40bc60, 0x40d670, 0x40b580, 0x40a204,  # waiting-list dim fills (Equip, Ability, Magic, Job, main menu under Row): grey text instead (finding 13)
    # GameClass::DrawScrollBar 0x3ea2c0: no end caps, the track runs the full height
    0x3ea424,  # the track draw: y = the bar's y, height = the whole bar
    0x3ea494,  # the top cap draw (s1 = y): off screen
    0x3ea50c,  # the bottom cap draw (s1 = y): off screen
    # step 4a: MenuClass::DrawMainMenu 0x409e80, the per-entry DrawBorderWindow(gfx, x w2, y, w, h, ...) of the normal and the mode 7 loop:
    # the ten command rows are one text column in the command window, so the entry frames are moved off screen (records: enhance.c cmd_*)
    0x40a0bc,
    0x40a428,
    0x408164, 0x408238, 0x408874, 0x409354,  # step 6a: shop Buy / Sell tab frames (DrawShopBg) and the buy / sell list row frames, off screen
    0x406100, 0x406134,  # owner 12-08 night: DrawWidget's pressed-highlight FillRects (x1 = x) of a hidden / frameless zone (x26 = the entry): off screen
    0x4081c0, 0x4082a4,  # gap step 12-08 night: DrawShopBg's Buy / Sell label drawString (x w2 = strip + 117 / + 348, centred): one compact centred pair
    0x4081c4, 0x4082a8,  # cosmetic 12-08: DrawShopBg `cbz w28` before the inactive Buy / Sell tab's dark alpha-0x80 slab: w28 = 0 skips it (frames are gone)
    0x3f4c08, 0x3f4d6c,  # step 6b: JobsMenuListControl::Draw per-row DrawBorderWindow (w2 = x); gated on the field choice list FieldClass+0xfc08
    # step 6d: config page. 0x418c38 / 0x418c74 / 0x418ca8: JobsMenuHolizontalBar::Draw gradient fill / thumb icon / thumb frame (stepped meter);
    # 0x3f84e0 / 0x3f876c / 0x3f8538 / 0x3f8824: InitMenuItemCtrl case 2, page 0: the Control row dropped, the minimap row moved up
    0x418c38, 0x418c74, 0x418ca8, 0x3f84e0, 0x3f876c, 0x3f8538, 0x3f8824,
    0x3f8584,  # B41: page 0's row 0x1aa value frame (type-7 JobsMenuButton, y w6) moves up with its label
    # step 6c: compact save list (6 rows of 44): AddWidget row 1-4 y / h (0x3ecd50 0x3ecdb8 0x3ece20 0x3ece88), rows 5-6 added after the 4th (0x3ece8c),
    # SetScroll pitch (0x3ecec0), DrawSaveSlot row y pitch (0x3eebb0) and DrawEdge height (0x3eec5c)
    0x3ecd50, 0x3ecdb8, 0x3ece20, 0x3ece88, 0x3ece8c, 0x3ecec0, 0x3eebb0, 0x3eec5c, 0x3eec60,
    0x385278, 0x38527c,  # owner 12-08: BattleDraw's DrawBtlBg call: push + translate up by band_up() before, pop after
    0x3880c4,  # step 6j: DrawPlayerParamWindow's per-member DrawBorderWindow (w4 = width): widened by the wide margin over the hidden drawer's space
    0x40a6c8,  # step 4a: the main-menu cursor DrawCursor(w1 = rec x - 8, ...): the hand moved 22 left, off the left-aligned label
    0x40d8a4, 0x40d8a8, 0x40d950, 0x40d9ac, 0x40d2b0, 0x40d334, 0x3c4bf4, 0x3c54bc, 0x40c4c4, 0x40e3bc, 0x40b9bc, 0x4087cc, 0x409270,  # finding 22b: DrawMagic type label / equipped E icon (+ after it: pop)
    0x385618, 0x385654, 0x3856b4, 0x3856d0, 0x385774, 0x3848b0,  # finding 23: the spoils block + its A paging (IsBtlWait)
    0x385678,  # B75: BattleResultDraw's spoils list window full width
    0x3ef724, 0x3ef754,  # finding 20: DrawMemberInfo's portrait boxes
    0x40b794,  # finding 19: DrawJob's popup hand x
    0x40ad74, 0x418bd8, 0x3f61b0,  # B69 (+ the Item target-pick box): DrawJob's grid cell frames, the config slider's track frame: off screen
    0x40b640, 0x40b6d0,  # walk W13: DrawJob popup row frames (DrawBorderWindow, records 0x45 / 0x46), off screen
    0x409f54,  # walk W11: DrawMainMenu's DrawLayoutData(w1 = 0x2e / 0x30 / 0x2c, x w2): Row's empty Back-pill window (0x2e) off screen
    0x40ecb4, 0x40ef58,  # walk W12: DrawStatus page 2 table cells (equipment rows / command rows, DrawBorderWindow x w2): frameless
    0x407d88,  # walk W18: DrawShop's Buy / Sell tab hand (DrawCursor x w1): off screen
    0x40d36c,  # walk W8: DrawMagic's spell-grid hand (DrawCursor, x w1): off screen while the type list has the focus (+0x40 == 0)
    0x3ae8b4,  # walk W9: JobsMenuMemberInfoItem::Draw row frame (DrawBorderWindow, style w7): unlit rows frameless in the field target pick
    0x402c58, 0x3fd7e4, 0x3fdd6c, 0x400458,  # walk W14 (B42 Q-w1): `str wzr,[x19,#0x14]` back to the main menu from Job / Magic / Status (SelectMember), Ability, Equip: +0x44 = 1 (land on the member pick)
}

SZ = {"b": 1, "h": 2, "s": 4, "d": 8, "q": 16}

# Opt-in coverage (FFD_COVERAGE=1 in the environment): every function entry and every label (branch target) bumps a
# counter, and cov.c holds the table (src/runtime/cov.c dumps it). Off by default: the output is then unchanged.
COVERAGE = os.environ.get("FFD_COVERAGE") == "1"


# ---------------------------------------------------------------- operand text helpers

def split_ops(op_str):
    out, depth, cur = [], 0, ""
    for ch in op_str:
        if ch in "[{":
            depth += 1
        elif ch in "]}":
            depth -= 1
        if ch == "," and depth == 0:
            out.append(cur.strip())
            cur = ""
        else:
            cur += ch
    if cur.strip():
        out.append(cur.strip())
    return out


ARR = {"16b": (16, 8), "8b": (8, 8), "8h": (8, 16), "4h": (4, 16), "4s": (4, 32), "2s": (2, 32),
       "2d": (2, 64), "1d": (1, 64), "1q": (1, 128)}
LANE = {8: "b", 16: "h", 32: "s", 64: "d"}
LANE_S = {8: "sb", 16: "sh", 32: "ss", 64: "sd"}
LANE_F = {32: "f", 64: "df"}


def varr(tok):
    """'v3.4s' -> (3, lanes, esize); 'v0.s[1]' -> (0, 'idx', esize, index)."""
    m = re.fullmatch(r"v(\d+)\.(\d+[bhsdq])", tok)
    if m:
        lanes, es = ARR[m.group(2)]
        return int(m.group(1)), lanes, es
    m = re.fullmatch(r"v(\d+)\.([bhsd])\[(0x[0-9a-f]+|\d+)\]", tok)
    if m:
        return int(m.group(1)), "idx", {"b": 8, "h": 16, "s": 32, "d": 64}[m.group(2)], int(m.group(3), 0)
    return None


def imm_of(tok):
    tok = tok.strip().lstrip("#")
    return int(tok, 0)


# ---------------------------------------------------------------- the translator

class Gen:
    def __init__(self, elf_path, funcs_tsv, jt_path):
        self.f = open(elf_path, "rb")
        self.elf = ELFFile(self.f)
        self.md = Cs(CS_ARCH_ARM64, CS_MODE_ARM)
        self.md.detail = True
        text = self.elf.get_section_by_name(".text")
        plt = self.elf.get_section_by_name(".plt")
        self.text_lo, self.text_hi = text["sh_addr"], text["sh_addr"] + text["sh_size"]
        self.code = {}
        for sec in (text, plt):
            self.code[sec["sh_addr"]] = sec.data()
        self.plt_lo, self.plt_hi = plt["sh_addr"], plt["sh_addr"] + plt["sh_size"]
        self.syms = {}      # name -> value (defined)
        self.symnames = {}  # value -> name
        dynsym = self.elf.get_section_by_name(".dynsym")
        for s in dynsym.iter_symbols():
            if s["st_shndx"] != "SHN_UNDEF" and s.name:
                self.syms[s.name] = s["st_value"]
                if s["st_info"]["type"] == "STT_FUNC":
                    self.symnames.setdefault(s["st_value"], s.name)
        self.load_jumptables(jt_path)
        self.load_plt()
        self.load_functions(funcs_tsv)
        self.unimpl = collections.Counter()
        self.unimpl_where = {}
        self.unresolved = []
        self.imports_used = set()

    # ---- metadata
    def load_jumptables(self, path):
        self.jt = {}
        for line in open(path):
            p = [int(x, 16) for x in line.split()]
            if p:
                self.jt[p[0]] = p[1:]

    def load_plt(self):
        """Map each PLT entry to ('func', offset) or ('import', name)."""
        got_sym = {}
        dynsym = self.elf.get_section_by_name(".dynsym")
        for sec in self.elf.iter_sections():
            if isinstance(sec, RelocationSection) and sec.name == ".rela.plt":
                for r in sec.iter_relocations():
                    s = dynsym.get_symbol(r["r_info_sym"])
                    got_sym[r["r_offset"]] = s
        self.plt = {}
        data = self.code[self.plt_lo]
        insns = list(self.md.disasm(data, self.plt_lo))
        for k, ins in enumerate(insns):
            if ins.mnemonic == "adrp" and k + 3 < len(insns) and insns[k + 1].mnemonic == "ldr" \
                    and insns[k + 3].mnemonic == "br" and ins.address >= self.plt_lo + 32:
                page = ins.operands[1].imm
                disp = insns[k + 1].operands[1].mem.disp
                s = got_sym.get(page + disp)
                if s is None:
                    continue
                if s["st_shndx"] != "SHN_UNDEF":
                    self.plt[ins.address] = ("func", s["st_value"], s.name)
                else:
                    self.plt[ins.address] = ("import", s.name, s.name)

    def load_functions(self, funcs_tsv):
        starts = set()
        self.fde_end = {}
        dwarf = self.elf.get_dwarf_info(follow_links=False)
        for e in dwarf.EH_CFI_entries():
            if isinstance(e, FDE):
                a, n = e.header["initial_location"], e.header["address_range"]
                if self.text_lo <= a < self.text_hi:
                    starts.add(a)
                    self.fde_end[a] = a + n
        for r in csv.DictReader(open(funcs_tsv), delimiter="\t"):
            if r["kind"] == "code":
                a = int(r["offset"], 16)
                if self.text_lo <= a < self.text_hi:
                    starts.add(a)
        for a in self.syms.values():
            if self.text_lo <= a < self.text_hi and a % 4 == 0:
                starts.add(a)
        # Iterate: any direct branch target outside its function and not a start becomes a start.
        self.decoded = {}
        while True:
            self.starts = sorted(starts)
            added = set()
            for k, s in enumerate(self.starts):
                end = self.func_end(k)
                for ins in self.insns(s, end):
                    for t in self.direct_targets(ins):
                        if self.text_lo <= t < self.text_hi and not (s <= t < end) and t not in starts:
                            added.add(t)
            if not added:
                break
            starts |= added
        self.starts = sorted(starts)

    def func_end(self, k):
        s = self.starts[k]
        nxt = self.starts[k + 1] if k + 1 < len(self.starts) else self.text_hi
        return nxt

    def insns(self, lo, hi):
        out = []
        a = lo
        while a < hi:
            ins = self.decoded.get(a)
            if ins is None:
                base = self.text_lo
                data = self.code[base]
                chunk = data[a - base:hi - base]
                got = list(self.md.disasm(chunk, a))
                for g in got:
                    self.decoded[g.address] = g
                if not got or got[0].address != a:
                    self.decoded[a] = None  # undecodable word
            ins = self.decoded.get(a)
            out.append((a, ins))
            a += 4
        return [i for a, i in out if i is not None] if False else out

    @staticmethod
    def direct_targets(ai):
        a, ins = ai
        if ins is None:
            return []
        m = ins.mnemonic
        if m in ("b", "bl") or m.startswith("b.") or m in ("cbz", "cbnz", "tbz", "tbnz"):
            return [ins.operands[-1].imm]
        return []

    # ---- emission
    def func_name(self, a):
        return f"f_{a:x}"

    def call_target(self, t):
        """C statement(s) to call guest address t directly."""
        if self.plt_lo <= t < self.plt_hi:
            p = self.plt.get(t)
            if p is None:
                raise Unimpl("plt?")
            if p[0] == "func":
                return f"{self.func_name(p[1])}(c);"
            self.imports_used.add(p[1])
            return f"imp_{p[1]}(c);"
        if t in self.start_set:
            return f"{self.func_name(t)}(c);"
        raise Unimpl(f"call into middle {t:#x}")

    @staticmethod
    def adr_table_base(body, i, lo, hi):
        """For the br at body[i]: if its register is 'adr base' + 'add ..., lsl #2' within the 8
        instructions before, return base (when inside [lo, hi)), else None."""
        reg = body[i][1].op_str.strip()
        for j in range(i - 1, max(-1, i - 9), -1):
            ins = body[j][1]
            if ins is None:
                return None
            ops = [o.strip() for o in ins.op_str.split(",")]
            if ins.mnemonic == "adr" and ops[0] == reg:
                base = ins.operands[1].imm
                return base if lo <= base < hi else None
            if ins.mnemonic == "add" and ops[0] == reg:
                continue  # base + scaled index
            if ops and ops[0] == reg:
                return None  # register set some other way
        return None

    def gen_function(self, k):
        s = self.starts[k]
        end = self.func_end(k)
        body = self.insns(s, end)
        labels = set()
        self.adr_jt = {}
        for i, ai in enumerate(body):
            for t in self.direct_targets(ai):
                if s <= t < end:
                    labels.add(t)
            a, ins = ai
            if ins is not None and ins.mnemonic == "br" and a in self.jt:
                for t in self.jt[a]:
                    if s <= t < end:
                        labels.add(t)
            elif ins is not None and ins.mnemonic == "br":
                base = self.adr_table_base(body, i, s, end)
                if base is not None:
                    # compiler's relative jump table (adr base; add r, base, idx, lsl #2; br r) that
                    # Ghidra didn't resolve: any instruction from base to the end can be the target
                    ts = [x for x, _ in body if base <= x < end]
                    self.adr_jt[a] = ts
                    labels.update(ts)
        self.cur = (s, end)
        self.labels = labels
        out = [f"void {self.func_name(s)}(ctx_t *c) {{",
               "    fl_t F = {0}; (void)F; uint64_t a_, t_; (void)a_; (void)t_;"]
        if COVERAGE:
            if not hasattr(self, "cov_fns"):
                self.cov_fns, self.cov_bbs = [], []
            bb = {a: len(self.cov_bbs) + i for i, a in enumerate(sorted(labels))}
            self.cov_fns.append((s, end - s, len(self.cov_bbs), len(bb)))
            self.cov_bbs.extend(sorted(labels))
            out.append(f"    g_cov_fn[{len(self.cov_fns) - 1}]++;")
        if s in INTERP_HOOKS:  # motion smoothing, observe only (interp.c)
            out.append(f"    if (g_interp_on) rt_interp(c, {s:#x});")
        if s in DEBUG_HOOKS:  # host debug hook at entry (src/runtime/hooks.c), off unless FFD_HOOKS is set
            out.append(f"    if (g_hook_on) rt_hook(c, {s:#x});")
        if s in HOST_OBSERVE:
            out.append(f"    rt_observe(c, {s:#x});")
        if s in HOST_REPLACE:  # as HOST_OVERRIDES, unconditional
            out.append(f"    if (rt_host_replace(c, {s:#x})) return;")
        if s in ENHANCE_HOOKS:  # as HOST_REPLACE, only while an enhancement is on
            # the main menu's scope hooks also run with the controller UI alone (the command window / party list widths, enhance.c cmd_measure)
            cond = "(g_enh_on || g_cui_on)" if s in (0x409e80, 0x3f7c84, 0x3ef3f0, 0x413988) else "g_enh_on"
            if s == 0x370d70:  # SetFixViewPort: the border art is never drawn, widescreen off included (owner 12-10)
                out.append(f"    rt_enhance(c, {s:#x});")
            else:
                out.append(f"    if ({cond} && rt_enhance(c, {s:#x})) return;")
        if s in JOBART_HOOKS:
            out.append(f"    rt_jobart(c, {s:#x});")
        if s in CTRLUI_HOOKS:
            out.append(f"    if (g_cui_on && rt_ctrlui(c, {s:#x})) return;")
        if s in FOURJOB_HOOKS:
            out.append(f"    if (g_fj_on && rt_fourjob(c, {s:#x})) return;")
        if s in HOST_OVERRIDES:  # nothing has run yet, so returning here is a plain guest return
            out.append(f"    if (g_pad_keys && rt_pad_override(c, {s:#x})) return;")
        name = self.symnames.get(s)
        if name:
            out[0] = f"/* {name} */\n" + out[0]
        last_term = False
        for a, ins in body:
            if a in labels:
                out.append(f"L_{a:x}:;" + (f" g_cov_bb[{bb[a]}]++;" if COVERAGE else ""))
            if ins is None:
                out.append(f"    UNIMPL({a:#x}); /* undecodable */")
                last_term = True
                continue
            try:
                stmts, term = self.translate(a, ins)
            except Exception as e:  # Unimpl or a handler that met an operand form it doesn't know
                key = ins.mnemonic
                self.unimpl[key] += 1
                self.unimpl_where.setdefault(key, f"{a:x}: {ins.mnemonic} {ins.op_str} ({e})")
                stmts, term = [f"UNIMPL({a:#x}); /* {ins.mnemonic} {ins.op_str} */"], True
            if a in LEVEL_PATCH:
                for o, n in LEVEL_PATCH[a]:
                    if not any(o in x for x in stmts):
                        raise SystemExit(f"LEVEL_PATCH {a:#x}: {o!r} not in {stmts}")
                    stmts = [x.replace(o, n) for x in stmts]
            out.append(f"    /* {a:x}: {ins.mnemonic} {ins.op_str} */")
            if a in LEVEL_PRE:
                out.append(f"    rt_level_pre(c, {a:#x});")
            if a in SAVEUI_PRE:
                out.append(f"    rt_saveui_pre(c, {a:#x});")
            if a in INTERP_PRE:
                out.append(f"    if (g_interp_on) rt_interp_pre(c, {a:#x});")
            if a in TITLE_PRE:
                out.append(f"    rt_title_pre(c, {a:#x});")
            if a in ENHANCE_PRE:
                out.append(f"    if (g_enh_on) rt_enhance_pre(c, {a:#x});")
            if a in CTRLUI_PRE:
                out.append(f"    if (g_cui_on) rt_ctrlui_pre(c, {a:#x});")
            out.extend("    " + x for x in stmts)
            last_term = term
        if not last_term:
            if end < self.text_hi and end in self.start_set:
                out.append(f"    {self.func_name(end)}(c); return; /* falls through */")
            else:
                out.append(f"    UNIMPL({end:#x}); /* runs off the end */")
        out.append("}")
        return "\n".join(out)

    def branch_to(self, t):
        s, e = self.cur
        if s <= t < e:
            return f"goto L_{t:x};"
        return f"{{ {self.call_target(t)} return; }}"

    # ---- addressing
    def mem_addr(self, ins, memop, extra=None):
        """-> (pre statements, address expr, post statements)."""
        base = ins.reg_name(memop.mem.base)
        b = R(base)
        disp = memop.mem.disp
        idx = ""
        if memop.mem.index:
            iname = ins.reg_name(memop.mem.index)
            iv = R(iname)
            ext = memop.ext
            if ext in (ARM64_EXT_SXTW,):
                iv = f"(uint64_t)(int64_t)(int32_t){iv}"
            elif ext == ARM64_EXT_UXTW:
                iv = f"(uint64_t)(uint32_t){iv}"
            elif ext in (0, ARM64_EXT_UXTX, ARM64_EXT_SXTX):
                pass
            else:
                raise Unimpl("mem ext")
            sh = memop.shift.value if memop.shift.type == ARM64_SFT_LSL else 0
            if memop.shift.type not in (0, ARM64_SFT_LSL):
                raise Unimpl("mem shift")
            idx = f" + ({iv} << {sh})" if sh else f" + {iv}"
        post = []
        pre = []
        if ins.writeback:
            if extra is not None:   # post-index
                addr = f"{b}{idx}"
                post.append(W(base, f"{b} + {extra}"))
            else:                    # pre-index
                pre.append(f"a_ = {b} + {disp}ll{idx};")
                pre.append(W(base, "a_"))
                return pre, "a_", post
        else:
            addr = f"{b} + {disp}ll{idx}" if disp else f"{b}{idx}"
        return pre, addr, post

    def post_amount(self, ins):
        """Post-index amount for SIMD structure loads/stores (from the text)."""
        m = re.search(r"\],\s*(#?-?0x[0-9a-f]+|#?-?\d+|[xw]\d+)$", ins.op_str)
        if not m:
            return None
        tok = m.group(1)
        if tok.lstrip("#-").startswith(("x", "w")):
            return R(tok)
        return f"{imm_of(tok)}ll"

    # ---- operand values
    def opval(self, ins, op, bits):
        """Second-operand value of a data-processing instruction, as a C expression of type UT(bits)."""
        T = UT(bits)
        if op.type in (ARM64_OP_IMM, ARM64_OP_CIMM):
            v = op.imm
            if op.shift.type == ARM64_SFT_LSL:
                v <<= op.shift.value
            elif op.shift.type:
                raise Unimpl("imm shift")
            return f"(({T}){v & ((1 << bits) - 1):#x}ull)"
        if op.type != ARM64_OP_REG:
            raise Unimpl("op type")
        name = ins.reg_name(op.reg)
        v = f"({T}){R(name)}"
        if op.ext:
            e = op.ext
            src = {ARM64_EXT_UXTB: "uint8_t", ARM64_EXT_UXTH: "uint16_t", ARM64_EXT_UXTW: "uint32_t",
                   ARM64_EXT_UXTX: "uint64_t", ARM64_EXT_SXTB: "int8_t", ARM64_EXT_SXTH: "int16_t",
                   ARM64_EXT_SXTW: "int32_t", ARM64_EXT_SXTX: "int64_t"}[e]
            v = f"({T})({ST(bits)})({src}){R(name)}"
            if op.shift.type == ARM64_SFT_LSL and op.shift.value:
                v = f"(({T}){v} << {op.shift.value})"
            return v
        st, sv = op.shift.type, op.shift.value
        if st == 0 or sv == 0 and st != ARM64_SFT_ROR:
            return v
        if st == ARM64_SFT_LSL:
            return f"(({T})({v} << {sv}))"
        if st == ARM64_SFT_LSR:
            return f"(({T})({v} >> {sv}))"
        if st == ARM64_SFT_ASR:
            return f"(({T})(({ST(bits)}){v} >> {sv}))"
        if st == ARM64_SFT_ROR:
            return f"ROR{bits}({v}, {sv})"
        raise Unimpl("shift")

    def cond(self, ins, cc=None):
        if cc is None:
            cc = CC.get(ins.cc)
            if cc is None:
                # aliases like cset keep the condition only in the text
                last = split_ops(ins.op_str)[-1]
                cc = CC_NAME.get(last)
        if cc is None:
            raise Unimpl("cond")
        return f"COND_{cc}(F)"

    # ---- main dispatch
    def translate(self, a, ins):
        m = ins.mnemonic
        ops = ins.operands
        names = [ins.reg_name(o.reg) if o.type == ARM64_OP_REG else None for o in ops]
        toks = split_ops(ins.op_str)

        # -- control flow
        if m == "b":
            return [self.branch_to(ops[0].imm)], True
        if m.startswith("b."):
            cc = CC_NAME[m[2:]]
            return [f"if (COND_{cc}(F)) {self.branch_to(ops[0].imm)}"], False
        if m == "bl":
            t = ops[0].imm
            return [f"c->x[30] = IMG({a + 4:#x});", self.call_target(t)], False
        if m == "blr":
            return [f"c->x[30] = IMG({a + 4:#x}); t_ = {R(names[0])};", "call_indirect(c, t_);"], False
        if m == "br":
            r = R(names[0])
            if a in self.jt and all(self.cur[0] <= t < self.cur[1] for t in self.jt[a]):
                cases = " ".join(f"case {t:#x}: goto L_{t:x};" for t in self.jt[a])
                return [f"switch ({r} - g_img) {{ {cases} default: unresolved_br(c, {a:#x}, {r}); return; }}"], True
            if a in self.jt:
                self.unresolved.append((a, "jump table leaves function"))
            if a in getattr(self, "adr_jt", {}):
                cases = " ".join(f"case {t:#x}: goto L_{t:x};" for t in self.adr_jt[a])
                return [f"switch ({r} - g_img) {{ {cases} default: call_indirect(c, {r}); return; }}"], True
            return [f"call_indirect(c, {r}); return;"], True
        if m == "ret":
            return ["return;"], True
        if m in ("cbz", "cbnz"):
            v = R(names[0])
            op = "==" if m == "cbz" else "!="
            return [f"if ({v} {op} 0) {self.branch_to(ops[1].imm)}"], False
        if m in ("tbz", "tbnz"):
            v = R(names[0])
            bit = ops[1].imm
            op = "==" if m == "tbz" else "!="
            return [f"if ((({v} >> {bit}) & 1) {op} 0) {self.branch_to(ops[2].imm)}"], False

        # -- hints and system
        if m in ("nop", "bti", "paciasp", "autiasp", "autia1716", "autib1716", "hint", "pacibsp",
                 "autibsp", "xpaclri", "dmb", "dsb", "isb", "prfm", "prfum", "yield"):
            return [], False
        if m in ("udf", "brk", "hlt"):
            return [f"guest_trap(c, {a:#x});"], True
        if m == "mrs":
            if "tpidr_el0" in ins.op_str:
                return [W(names[0], "c->tpidr")], False
            raise Unimpl("mrs")
        if m == "msr":
            raise Unimpl("msr")

        h = getattr(self, "i_" + m.replace(".", "_"), None)
        if h is None:
            raise Unimpl("no handler")
        return h(a, ins, ops, names, toks), False

    # ================================================================ integer
    def i_mov(self, a, ins, ops, names, toks):
        if toks[0].startswith("v") or names[0] and vreg(names[0]):
            return self.vmov(a, ins, ops, names, toks)
        if gpr(names[0]) and len(ops) > 1 and ops[1].type == ARM64_OP_REG and vreg(names[1] or ""):
            return self.vmov(a, ins, ops, names, toks)  # mov w0, v0.s[1] (umov)
        bits = bits_of(names[0])
        if ops[1].type in (ARM64_OP_IMM, ARM64_OP_CIMM):
            return [W(names[0], f"(({UT(bits)}){ops[1].imm & ((1 << bits) - 1):#x}ull)")]
        return [W(names[0], R(names[1]))]

    def i_movz(self, a, ins, ops, names, toks):
        return [W(names[0], f"{self.opval(ins, ops[1], bits_of(names[0]))}")]

    def i_movn(self, a, ins, ops, names, toks):
        bits = bits_of(names[0])
        return [W(names[0], f"~{self.opval(ins, ops[1], bits)}")]

    def i_movk(self, a, ins, ops, names, toks):
        bits = bits_of(names[0])
        sh = ops[1].shift.value if ops[1].shift.type == ARM64_SFT_LSL else 0
        mask = (0xFFFF << sh)
        return [W(names[0], f"({R(names[0])} & ~{mask:#x}ull) | ({ops[1].imm & 0xFFFF:#x}ull << {sh})")]

    def arith(self, ins, ops, names, sub, setflags, carry=False):
        d = names[0]
        bits = bits_of(d)
        T = UT(bits)
        if len(ops) == 2:  # cmp/cmn/neg/negs/ngc
            raise Unimpl("arith 2 ops")
        x = f"({T}){R(names[1])}"
        y = self.opval(ins, ops[2], bits)
        if not setflags:
            return [W(d, f"({T})({x} {'-' if sub else '+'} {y})")]
        fn = f"{'SUB' if sub else 'ADD'}S{bits}"
        return [W(d, f"{fn}(&F, {x}, {y})")]

    def i_add(self, a, ins, ops, names, toks):
        if toks[0].startswith("v") or vreg(names[0]):
            return self.vbin(ins, toks, "+")
        return self.arith(ins, ops, names, False, False)

    def i_sub(self, a, ins, ops, names, toks):
        if toks[0].startswith("v") or vreg(names[0]):
            return self.vbin(ins, toks, "-")
        return self.arith(ins, ops, names, True, False)

    def i_adds(self, a, ins, ops, names, toks):
        return self.arith(ins, ops, names, False, True)

    def i_subs(self, a, ins, ops, names, toks):
        return self.arith(ins, ops, names, True, True)

    def i_cmp(self, a, ins, ops, names, toks):
        bits = bits_of(names[0])
        return [f"(void)SUBS{bits}(&F, ({UT(bits)}){R(names[0])}, {self.opval(ins, ops[1], bits)});"]

    def i_cmn(self, a, ins, ops, names, toks):
        bits = bits_of(names[0])
        return [f"(void)ADDS{bits}(&F, ({UT(bits)}){R(names[0])}, {self.opval(ins, ops[1], bits)});"]

    def i_neg(self, a, ins, ops, names, toks):
        if toks[0].startswith("v"):
            return self.vun(ins, toks, "neg")
        bits = bits_of(names[0])
        return [W(names[0], f"({UT(bits)})(0 - {self.opval(ins, ops[1], bits)})")]

    def i_negs(self, a, ins, ops, names, toks):
        bits = bits_of(names[0])
        return [W(names[0], f"SUBS{bits}(&F, 0, {self.opval(ins, ops[1], bits)})")]

    def i_adr(self, a, ins, ops, names, toks):
        return [W(names[0], f"IMG({ops[1].imm:#x})")]

    def i_adrp(self, a, ins, ops, names, toks):
        return [W(names[0], f"IMG({ops[1].imm:#x})")]

    def logic(self, ins, ops, names, op, toks, invert=False, setflags=False):
        if toks[0].startswith("v"):
            return self.vlogic(ins, toks, op, invert)
        d = names[0]
        bits = bits_of(d)
        T = UT(bits)
        y = self.opval(ins, ops[2], bits)
        if invert:
            y = f"(({T})~{y})"
        expr = f"({T})(({T}){R(names[1])} {op} {y})"
        if setflags:
            return [f"t_ = {expr};", f"LOGICFLAGS{bits}(&F, t_);", W(d, "t_")]
        return [W(d, expr)]

    def i_and(self, a, ins, ops, names, toks):
        return self.logic(ins, ops, names, "&", toks)

    def i_orr(self, a, ins, ops, names, toks):
        if toks[0].startswith("v") and toks[1].startswith("#"):
            return self.vmovi(ins, toks, "orr")
        return self.logic(ins, ops, names, "|", toks)

    def i_eor(self, a, ins, ops, names, toks):
        return self.logic(ins, ops, names, "^", toks)

    def i_bic(self, a, ins, ops, names, toks):
        if toks[0].startswith("v") and toks[1].startswith("#"):  # bic vd.4s, #imm{, lsl}
            return self.vmovi(ins, toks, "bic")
        return self.logic(ins, ops, names, "&", toks, invert=True)

    def i_orn(self, a, ins, ops, names, toks):
        return self.logic(ins, ops, names, "|", toks, invert=True)

    def i_ands(self, a, ins, ops, names, toks):
        return self.logic(ins, ops, names, "&", toks, setflags=True)

    def i_bics(self, a, ins, ops, names, toks):
        return self.logic(ins, ops, names, "&", toks, invert=True, setflags=True)

    def i_tst(self, a, ins, ops, names, toks):
        bits = bits_of(names[0])
        T = UT(bits)
        return [f"LOGICFLAGS{bits}(&F, ({T})(({T}){R(names[0])} & {self.opval(ins, ops[1], bits)}));"]

    def i_mvn(self, a, ins, ops, names, toks):
        if toks[0].startswith("v"):
            return self.vun(ins, toks, "not")
        bits = bits_of(names[0])
        return [W(names[0], f"({UT(bits)})~{self.opval(ins, ops[1], bits)}")]

    def shift(self, ins, ops, names, kind, toks):
        if toks[0].startswith("v"):
            raise Unimpl("vector shift alias")
        d = names[0]
        bits = bits_of(d)
        T, S = UT(bits), ST(bits)
        x = f"({T}){R(names[1])}"
        if ops[2].type == ARM64_OP_REG:
            n = f"(({T}){R(names[2])} & {bits - 1})"
        else:
            n = str(ops[2].imm)
        if kind == "lsl":
            e = f"({T})({x} << {n})"
        elif kind == "lsr":
            e = f"({T})({x} >> {n})"
        elif kind == "asr":
            e = f"({T})(({S}){x} >> {n})"
        else:
            e = f"ROR{bits}({x}, {n})"
        return [W(d, e)]

    def i_lsl(self, a, ins, ops, names, toks):
        return self.shift(ins, ops, names, "lsl", toks)

    def i_lsr(self, a, ins, ops, names, toks):
        return self.shift(ins, ops, names, "lsr", toks)

    def i_asr(self, a, ins, ops, names, toks):
        return self.shift(ins, ops, names, "asr", toks)

    def i_ror(self, a, ins, ops, names, toks):
        return self.shift(ins, ops, names, "ror", toks)

    def i_mul(self, a, ins, ops, names, toks):
        if toks[0].startswith("v"):
            return self.vbin(ins, toks, "*")
        bits = bits_of(names[0])
        T = UT(bits)
        return [W(names[0], f"({T})(({T}){R(names[1])} * ({T}){R(names[2])})")]

    def i_mneg(self, a, ins, ops, names, toks):
        bits = bits_of(names[0])
        T = UT(bits)
        return [W(names[0], f"({T})(0 - ({T}){R(names[1])} * ({T}){R(names[2])})")]

    def i_madd(self, a, ins, ops, names, toks):
        bits = bits_of(names[0])
        T = UT(bits)
        return [W(names[0], f"({T})(({T}){R(names[3])} + ({T}){R(names[1])} * ({T}){R(names[2])})")]

    def i_msub(self, a, ins, ops, names, toks):
        bits = bits_of(names[0])
        T = UT(bits)
        return [W(names[0], f"({T})(({T}){R(names[3])} - ({T}){R(names[1])} * ({T}){R(names[2])})")]

    def i_smull(self, a, ins, ops, names, toks):
        if toks[0].startswith("v"):
            return self.vlong(ins, toks, "smull")
        return [W(names[0], f"(int64_t)(int32_t){R(names[1])} * (int64_t)(int32_t){R(names[2])}")]

    def i_umull(self, a, ins, ops, names, toks):
        if toks[0].startswith("v"):
            return self.vlong(ins, toks, "umull")
        return [W(names[0], f"(uint64_t)(uint32_t){R(names[1])} * (uint64_t)(uint32_t){R(names[2])}")]

    def i_smaddl(self, a, ins, ops, names, toks):
        return [W(names[0], f"{R(names[3])} + (uint64_t)((int64_t)(int32_t){R(names[1])} * (int64_t)(int32_t){R(names[2])})")]

    def i_umaddl(self, a, ins, ops, names, toks):
        return [W(names[0], f"{R(names[3])} + (uint64_t)(uint32_t){R(names[1])} * (uint64_t)(uint32_t){R(names[2])}")]

    def i_smsubl(self, a, ins, ops, names, toks):
        return [W(names[0], f"{R(names[3])} - (uint64_t)((int64_t)(int32_t){R(names[1])} * (int64_t)(int32_t){R(names[2])})")]

    def i_smulh(self, a, ins, ops, names, toks):
        return [W(names[0], f"(uint64_t)(((__int128)(int64_t){R(names[1])} * (__int128)(int64_t){R(names[2])}) >> 64)")]

    def i_umulh(self, a, ins, ops, names, toks):
        return [W(names[0], f"(uint64_t)(((unsigned __int128){R(names[1])} * (unsigned __int128){R(names[2])}) >> 64)")]

    def i_sdiv(self, a, ins, ops, names, toks):
        bits = bits_of(names[0])
        return [W(names[0], f"SDIV{bits}(({ST(bits)}){R(names[1])}, ({ST(bits)}){R(names[2])})")]

    def i_udiv(self, a, ins, ops, names, toks):
        bits = bits_of(names[0])
        T = UT(bits)
        return [W(names[0], f"UDIV{bits}(({T}){R(names[1])}, ({T}){R(names[2])})")]

    # bitfield
    def i_ubfx(self, a, ins, ops, names, toks):
        bits = bits_of(names[0])
        lsb, w = ops[2].imm, ops[3].imm
        return [W(names[0], f"(({UT(bits)}){R(names[1])} >> {lsb}) & {(1 << w) - 1:#x}ull")]

    def i_sbfx(self, a, ins, ops, names, toks):
        bits = bits_of(names[0])
        lsb, w = ops[2].imm, ops[3].imm
        S = ST(bits)
        return [W(names[0], f"({UT(bits)})((({S})(({UT(bits)}){R(names[1])} << {bits - lsb - w})) >> {bits - w})")]

    def i_ubfiz(self, a, ins, ops, names, toks):
        bits = bits_of(names[0])
        lsb, w = ops[2].imm, ops[3].imm
        return [W(names[0], f"({UT(bits)})((({UT(bits)}){R(names[1])} & {(1 << w) - 1:#x}ull) << {lsb})")]

    def i_sbfiz(self, a, ins, ops, names, toks):
        bits = bits_of(names[0])
        lsb, w = ops[2].imm, ops[3].imm
        S = ST(bits)
        return [W(names[0], f"({UT(bits)})(((({S})(({UT(bits)}){R(names[1])} << {bits - w})) >> {bits - w}) << {lsb})")]

    def i_bfi(self, a, ins, ops, names, toks):
        bits = bits_of(names[0])
        lsb, w = ops[2].imm, ops[3].imm
        mask = ((1 << w) - 1) << lsb
        T = UT(bits)
        return [W(names[0], f"({T})((({T}){R(names[0])} & ~({T}){mask:#x}ull) | ((({T}){R(names[1])} << {lsb}) & {mask:#x}ull))")]

    def i_bfxil(self, a, ins, ops, names, toks):
        bits = bits_of(names[0])
        lsb, w = ops[2].imm, ops[3].imm
        mask = (1 << w) - 1
        T = UT(bits)
        return [W(names[0], f"({T})((({T}){R(names[0])} & ~({T}){mask:#x}ull) | ((({T}){R(names[1])} >> {lsb}) & {mask:#x}ull))")]

    def i_sxtw(self, a, ins, ops, names, toks):
        return [W(names[0], f"(int64_t)(int32_t){R(names[1])}")]

    def i_sxth(self, a, ins, ops, names, toks):
        bits = bits_of(names[0])
        return [W(names[0], f"({UT(bits)})({ST(bits)})(int16_t){R(names[1])}")]

    def i_sxtb(self, a, ins, ops, names, toks):
        bits = bits_of(names[0])
        return [W(names[0], f"({UT(bits)})({ST(bits)})(int8_t){R(names[1])}")]

    def i_uxtb(self, a, ins, ops, names, toks):
        return [W(names[0], f"(uint8_t){R(names[1])}")]

    def i_uxth(self, a, ins, ops, names, toks):
        return [W(names[0], f"(uint16_t){R(names[1])}")]

    def i_rev(self, a, ins, ops, names, toks):
        bits = bits_of(names[0])
        return [W(names[0], f"__builtin_bswap{bits}(({UT(bits)}){R(names[1])})")]

    def i_rev16(self, a, ins, ops, names, toks):
        bits = bits_of(names[0])
        return [W(names[0], f"REV16_{bits}(({UT(bits)}){R(names[1])})")]

    def i_rbit(self, a, ins, ops, names, toks):
        if toks[0].startswith("v"):
            (d, ln, es), (n, _, _) = self.vtoks(toks, 2)
            return self.lanes_loop(d, ln, f"r_.b[i] = RBIT8(c->v[{n}].b[i]);")
        bits = bits_of(names[0])
        return [W(names[0], f"RBIT{bits}(({UT(bits)}){R(names[1])})")]

    def i_clz(self, a, ins, ops, names, toks):
        bits = bits_of(names[0])
        return [W(names[0], f"CLZ{bits}(({UT(bits)}){R(names[1])})")]

    # conditional select
    def i_csel(self, a, ins, ops, names, toks):
        if vreg(names[0]):
            raise Unimpl("fcsel via csel")
        return [W(names[0], f"{self.cond(ins)} ? {R(names[1])} : {R(names[2])}")]

    def i_csinc(self, a, ins, ops, names, toks):
        T = UT(bits_of(names[0]))
        return [W(names[0], f"{self.cond(ins)} ? {R(names[1])} : ({T})({R(names[2])} + 1)")]

    def i_csinv(self, a, ins, ops, names, toks):
        T = UT(bits_of(names[0]))
        return [W(names[0], f"{self.cond(ins)} ? {R(names[1])} : ({T})~{R(names[2])}")]

    def i_csneg(self, a, ins, ops, names, toks):
        T = UT(bits_of(names[0]))
        return [W(names[0], f"{self.cond(ins)} ? {R(names[1])} : ({T})(0 - {R(names[2])})")]

    def i_cset(self, a, ins, ops, names, toks):
        return [W(names[0], f"{self.cond(ins)} ? 1 : 0")]

    def i_csetm(self, a, ins, ops, names, toks):
        T = UT(bits_of(names[0]))
        return [W(names[0], f"{self.cond(ins)} ? ({T})~0ull : 0")]

    def i_cinc(self, a, ins, ops, names, toks):
        T = UT(bits_of(names[0]))
        return [W(names[0], f"{self.cond(ins)} ? ({T})({R(names[1])} + 1) : {R(names[1])}")]

    def i_cinv(self, a, ins, ops, names, toks):
        T = UT(bits_of(names[0]))
        return [W(names[0], f"{self.cond(ins)} ? ({T})~{R(names[1])} : {R(names[1])}")]

    def i_cneg(self, a, ins, ops, names, toks):
        T = UT(bits_of(names[0]))
        return [W(names[0], f"{self.cond(ins)} ? ({T})(0 - {R(names[1])}) : {R(names[1])}")]

    def ccmp(self, ins, ops, names, neg):
        bits = bits_of(names[0])
        T = UT(bits)
        y = self.opval(ins, ops[1], bits)
        nzcv = ops[2].imm
        fn = "ADDS" if neg else "SUBS"
        return [f"if ({self.cond(ins)}) (void){fn}{bits}(&F, ({T}){R(names[0])}, {y}); "
                f"else SETNZCV(&F, {nzcv});"]

    def i_ccmp(self, a, ins, ops, names, toks):
        return self.ccmp(ins, ops, names, False)

    def i_ccmn(self, a, ins, ops, names, toks):
        return self.ccmp(ins, ops, names, True)

    # ================================================================ memory
    LD = {"ldr": None, "ldur": None, "ldrb": ("u", 1), "ldurb": ("u", 1), "ldrh": ("u", 2),
          "ldurh": ("u", 2), "ldrsb": ("s", 1), "ldursb": ("s", 1), "ldrsh": ("s", 2),
          "ldursh": ("s", 2), "ldrsw": ("s", 4), "ldursw": ("s", 4)}
    STR = {"str": None, "stur": None, "strb": 1, "sturb": 1, "strh": 2, "sturh": 2}

    def load_into(self, name, addr, kind=None):
        """Statement loading `name` (x/w/b/h/s/d/q) from addr. kind = (signedness, size) for ldrb etc."""
        g = gpr(name)
        if g:
            bits = g[1]
            if kind is None:
                return W(name, f"LD{bits}({addr})")
            sgn, size = kind
            if sgn == "u":
                return W(name, f"LD{size * 8}({addr})")
            return W(name, f"({UT(bits)})({ST(bits)})(int{size * 8}_t)LD{size * 8}({addr})")
        n, k = vreg(name)
        if k == "q":
            return f"LDQ(&c->v[{n}], {addr});"
        return f"c->v[{n}].d[1] = 0; c->v[{n}].d[0] = LD{SZ[k] * 8}({addr});"

    def store_from(self, name, addr, size=None):
        g = gpr(name)
        if g:
            bits = size * 8 if size else g[1]
            return f"ST{bits}({addr}, {R(name)});"
        n, k = vreg(name)
        if k == "q":
            return f"STQ({addr}, &c->v[{n}]);"
        return f"ST{SZ[k] * 8}({addr}, c->v[{n}].d[0]);"

    def ldst(self, ins, ops, names, store, kind):
        mem = [o for o in ops if o.type == ARM64_OP_MEM]
        if not mem:
            if not store and ops[1].type in (ARM64_OP_IMM, ARM64_OP_CIMM):  # literal
                return [self.load_into(names[0], f"IMG({ops[1].imm:#x})", kind)]
            raise Unimpl("no mem op")
        memop = mem[0]
        extra = None
        k = ops.index(memop) if memop in ops else None
        tail = ops[-1]
        if ins.writeback and tail.type in (ARM64_OP_IMM, ARM64_OP_CIMM) and tail is not memop:
            extra = f"{tail.imm}ll"
        pre, addr, post = self.mem_addr(ins, memop, extra)
        if store:
            body = [self.store_from(names[0], f"({addr})", kind)]
        else:
            body = [self.load_into(names[0], f"({addr})", kind)]
        if post:
            # compute address before writeback; the loaded register may be the base only in UNPREDICTABLE cases
            seta = [] if addr == "a_" else [f"a_ = {addr};"]  # pre-index already left it in a_ (no self-assign)
            return pre + seta + [b.replace(f"({addr})", "(a_)") for b in body] + post
        return pre + body

    def ldstp(self, ins, ops, names, store, sext=False):
        memop = ops[2]
        extra = None
        if ins.writeback and len(ops) > 3:
            extra = f"{ops[3].imm}ll"
        pre, addr, post = self.mem_addr(ins, memop, extra)
        r0, r1 = names[0], names[1]
        g = gpr(r0)
        size = (g[1] // 8) if g else SZ[vreg(r0)[1]]
        if sext:
            size = 4
        stmts = pre + ([] if addr == "a_" else [f"a_ = {addr};"])  # pre-index already left it in a_
        if store:
            stmts += [self.store_from(r0, "a_"), self.store_from(r1, f"a_ + {size}")]
        else:
            if sext:
                stmts += [W(r0, "(int64_t)(int32_t)LD32(a_)"), W(r1, f"(int64_t)(int32_t)LD32(a_ + {size})")]
            else:
                stmts += [self.load_into(r0, "a_"), self.load_into(r1, f"a_ + {size}")]
        return stmts + post

    def i_ldp(self, a, ins, ops, names, toks):
        return self.ldstp(ins, ops, names, False)

    def i_stp(self, a, ins, ops, names, toks):
        return self.ldstp(ins, ops, names, True)

    def i_ldpsw(self, a, ins, ops, names, toks):
        return self.ldstp(ins, ops, names, False, sext=True)

    def i_ldar(self, a, ins, ops, names, toks):
        return [self.load_into(names[0], R(ins.reg_name(ops[1].mem.base)))]

    def i_ldarb(self, a, ins, ops, names, toks):
        return [W(names[0], f"LD8({R(ins.reg_name(ops[1].mem.base))})")]

    def i_ldaxr(self, a, ins, ops, names, toks):
        return [self.load_into(names[0], R(ins.reg_name(ops[1].mem.base)))]

    def i_stlr(self, a, ins, ops, names, toks):
        return [self.store_from(names[0], R(ins.reg_name(ops[1].mem.base)))]

    def i_stlrb(self, a, ins, ops, names, toks):
        return [self.store_from(names[0], R(ins.reg_name(ops[1].mem.base)), 1)]

    def i_stlxr(self, a, ins, ops, names, toks):
        # single-threaded-equivalent exclusive: always succeeds (guarded by the runtime's atomics lock)
        return [self.store_from(names[1], R(ins.reg_name(ops[2].mem.base))), W(names[0], "0")]

    def i_ldaddal(self, a, ins, ops, names, toks):
        bits = bits_of(names[0])
        addr = R(ins.reg_name(ops[2].mem.base))
        return [f"t_ = ATOMIC_ADD{bits}({addr}, ({UT(bits)}){R(names[0])});", W(names[1], "t_")]

    def i_swpal(self, a, ins, ops, names, toks):
        bits = bits_of(names[0])
        addr = R(ins.reg_name(ops[2].mem.base))
        return [f"t_ = ATOMIC_SWP{bits}({addr}, ({UT(bits)}){R(names[0])});", W(names[1], "t_")]

    # ================================================================ floating point (scalar)
    def fv(self, name):
        """C rvalue of a scalar FP register as float/double."""
        n, k = vreg(name)
        if k == "s":
            return f"c->v[{n}].f[0]"
        if k == "d":
            return f"c->v[{n}].df[0]"
        raise Unimpl("half/byte fp")

    def fw(self, name, expr):
        n, k = vreg(name)
        if k == "s":
            return f"WF32(c, {n}, {expr});"
        if k == "d":
            return f"WF64(c, {n}, {expr});"
        raise Unimpl("fp write kind")

    def fbin(self, ins, names, toks, op):
        if toks[0].startswith("v"):
            return self.vfbin(ins, toks, op)
        return [self.fw(names[0], f"{self.fv(names[1])} {op} {self.fv(names[2])}")]

    def i_fadd(self, a, ins, ops, names, toks):
        return self.fbin(ins, names, toks, "+")

    def i_fsub(self, a, ins, ops, names, toks):
        return self.fbin(ins, names, toks, "-")

    def i_fmul(self, a, ins, ops, names, toks):
        if len(toks) == 3 and "[" in toks[2] and not toks[0].startswith("v"):
            e = varr(toks[2])
            return [self.fw(toks[0], f"{self.fv(toks[1])} * c->v[{e[0]}].{LANE_F[e[2]]}[{e[3]}]")]
        if len(toks) == 3 and "[" in toks[2]:
            return self.vfelem(ins, toks, "mul")
        return self.fbin(ins, names, toks, "*")

    def i_fdiv(self, a, ins, ops, names, toks):
        return self.fbin(ins, names, toks, "/")

    def i_fnmul(self, a, ins, ops, names, toks):
        return [self.fw(names[0], f"-({self.fv(names[1])} * {self.fv(names[2])})")]

    def fsuffix(self, name):
        return "f" if vreg(name)[1] == "s" else ""

    def i_fmadd(self, a, ins, ops, names, toks):
        s = self.fsuffix(names[0])
        return [self.fw(names[0], f"fma{s}({self.fv(names[1])}, {self.fv(names[2])}, {self.fv(names[3])})")]

    def i_fmsub(self, a, ins, ops, names, toks):
        s = self.fsuffix(names[0])
        return [self.fw(names[0], f"fma{s}(-{self.fv(names[1])}, {self.fv(names[2])}, {self.fv(names[3])})")]

    def i_fnmadd(self, a, ins, ops, names, toks):
        s = self.fsuffix(names[0])
        # FNMADD = -(a*b) - c: negate the operands, not the sum (an exact-zero result keeps ARM's sign)
        return [self.fw(names[0], f"fma{s}(-{self.fv(names[1])}, {self.fv(names[2])}, -{self.fv(names[3])})")]

    def i_fnmsub(self, a, ins, ops, names, toks):
        s = self.fsuffix(names[0])
        return [self.fw(names[0], f"fma{s}({self.fv(names[1])}, {self.fv(names[2])}, -{self.fv(names[3])})")]

    def i_fneg(self, a, ins, ops, names, toks):
        if toks[0].startswith("v"):
            return self.vfun(ins, toks, "-")
        return [self.fw(names[0], f"-{self.fv(names[1])}")]

    def i_fabs(self, a, ins, ops, names, toks):
        if toks[0].startswith("v"):
            return self.vfun(ins, toks, "fabs")
        return [self.fw(names[0], f"fabs{self.fsuffix(names[0])}({self.fv(names[1])})")]

    def i_fsqrt(self, a, ins, ops, names, toks):
        return [self.fw(names[0], f"sqrt{self.fsuffix(names[0])}({self.fv(names[1])})")]

    def i_fmax(self, a, ins, ops, names, toks):
        if toks[0].startswith("v"):
            raise Unimpl("vector fmax")
        s = "32" if vreg(names[0])[1] == "s" else "64"
        return [self.fw(names[0], f"FMAX{s}({self.fv(names[1])}, {self.fv(names[2])})")]

    def i_fmin(self, a, ins, ops, names, toks):
        if toks[0].startswith("v"):
            raise Unimpl("vector fmin")
        s = "32" if vreg(names[0])[1] == "s" else "64"
        return [self.fw(names[0], f"FMIN{s}({self.fv(names[1])}, {self.fv(names[2])})")]

    def i_frintx(self, a, ins, ops, names, toks):
        if toks[0].startswith("v"):
            return self.vfun(ins, toks, "rint")
        return [self.fw(names[0], f"rint{self.fsuffix(names[0])}({self.fv(names[1])})")]

    def i_frintp(self, a, ins, ops, names, toks):
        return [self.fw(names[0], f"ceil{self.fsuffix(names[0])}({self.fv(names[1])})")]

    def i_frintm(self, a, ins, ops, names, toks):
        return [self.fw(names[0], f"floor{self.fsuffix(names[0])}({self.fv(names[1])})")]

    def i_frintz(self, a, ins, ops, names, toks):
        return [self.fw(names[0], f"trunc{self.fsuffix(names[0])}({self.fv(names[1])})")]

    def i_frinta(self, a, ins, ops, names, toks):
        return [self.fw(names[0], f"round{self.fsuffix(names[0])}({self.fv(names[1])})")]

    def i_fcmp(self, a, ins, ops, names, toks):
        x = self.fv(names[0])
        y = "0.0" if len(ops) < 2 or ops[1].type == ARM64_OP_FP or names[1] is None else self.fv(names[1])
        return [f"FCMP(&F, {x}, {y});"]

    i_fcmpe = i_fcmp

    def i_fccmp(self, a, ins, ops, names, toks):
        x, y = self.fv(names[0]), self.fv(names[1])
        return [f"if ({self.cond(ins)}) FCMP(&F, {x}, {y}); else SETNZCV(&F, {ops[2].imm});"]

    i_fccmpe = i_fccmp

    def i_fcsel(self, a, ins, ops, names, toks):
        return [self.fw(names[0], f"{self.cond(ins)} ? {self.fv(names[1])} : {self.fv(names[2])}")]

    def i_fcvt(self, a, ins, ops, names, toks):
        d, s = vreg(names[0]), vreg(names[1])
        if d[1] == "d" and s[1] == "s":
            return [self.fw(names[0], f"(double)c->v[{s[0]}].f[0]")]
        if d[1] == "s" and s[1] == "d":
            return [self.fw(names[0], f"(float)c->v[{s[0]}].df[0]")]
        if d[1] == "h" and s[1] == "s":
            return [f"WH16(c, {d[0]}, F32TOF16(c->v[{s[0]}].f[0]));"]
        if d[1] == "s" and s[1] == "h":
            return [self.fw(names[0], f"F16TOF32(c->v[{s[0]}].h[0])")]
        raise Unimpl("fcvt kind")

    def fcvt_int(self, ins, ops, names, toks, mode, signed):
        if toks[0].startswith("v"):
            return self.vfcvt_int(ins, toks, mode, signed)
        if not gpr(names[0]):
            n, k = vreg(names[0])
            fb = 32 if k == "s" else 64
            fn = f"FCVT{'S' if signed else 'U'}{fb}_{fb}"
            v = self.fv(names[1])
            if len(toks) > 2 and toks[2].startswith("#"):  # fixed point into an FP register
                if mode:
                    raise Unimpl("fixed-point fcvt with rounding mode")
                v = f"({v} * {float(1 << int(toks[2][1:], 0))!r}{'f' if fb == 32 else ''})"
            inner = f"{mode}({v})" if mode else v
            return [f"c->v[{n}].d[1] = 0; c->v[{n}].d[0] = (uint{fb}_t){fn}({inner});"]
        bits = bits_of(names[0])
        src = vreg(names[1])
        fb = 32 if src[1] == "s" else 64
        fn = f"FCVT{'S' if signed else 'U'}{bits}_{fb}"
        val = self.fv(names[1])
        if len(toks) > 2 and toks[2].startswith("#"):  # fixed point: fcvtzs w9, s0, #3 = (int)(s0 * 2^3)
            if mode:
                raise Unimpl("fixed-point fcvt with rounding mode")
            scale = float(1 << int(toks[2][1:], 0))  # power of two: the multiply is exact
            val = f"({val} * {scale!r}{'f' if fb == 32 else ''})"
        return [W(names[0], f"{fn}({mode}({val}))" if mode else f"{fn}({val})")]

    def i_fcvtzs(self, a, ins, ops, names, toks):
        return self.fcvt_int(ins, ops, names, toks, "", True)

    def i_fcvtzu(self, a, ins, ops, names, toks):
        return self.fcvt_int(ins, ops, names, toks, "", False)

    def i_fcvtms(self, a, ins, ops, names, toks):
        f = "floorf" if vreg(names[1])[1] == "s" else "floor"
        return self.fcvt_int(ins, ops, names, toks, f, True)

    def i_fcvtps(self, a, ins, ops, names, toks):
        f = "ceilf" if vreg(names[1])[1] == "s" else "ceil"
        return self.fcvt_int(ins, ops, names, toks, f, True)

    def i_fcvtas(self, a, ins, ops, names, toks):
        f = "roundf" if vreg(names[1])[1] == "s" else "round"
        return self.fcvt_int(ins, ops, names, toks, f, True)

    def int_to_fp(self, ins, names, toks, signed):
        if toks[0].startswith("v"):
            return self.vcvt_fp(ins, toks, signed)
        d = vreg(names[0])
        ft = "float" if d[1] == "s" else "double"
        div = ""
        if len(toks) > 2 and toks[2].startswith("#"):  # fixed point: scvtf s0, w1, #4 = w1 / 2^4 (exact power of two)
            div = f" / {float(1 << int(toks[2][1:], 0))!r}{'f' if ft == 'float' else ''}"
        g = gpr(names[1])
        if g:
            bits = g[1]
            src = f"({ST(bits) if signed else UT(bits)}){R(names[1])}"
        else:  # scvtf s0, s1 (integer in an FP register)
            s = vreg(names[1])
            if s[1] == "s":
                src = f"(int32_t)c->v[{s[0]}].s[0]" if signed else f"c->v[{s[0]}].s[0]"
            else:
                src = f"(int64_t)c->v[{s[0]}].d[0]" if signed else f"c->v[{s[0]}].d[0]"
        return [self.fw(names[0], f"({ft}){src}{div}")]

    def i_scvtf(self, a, ins, ops, names, toks):
        return self.int_to_fp(ins, names, toks, True)

    def i_ucvtf(self, a, ins, ops, names, toks):
        return self.int_to_fp(ins, names, toks, False)

    def i_fmov(self, a, ins, ops, names, toks):
        d = toks[0]
        if ops[1].type == ARM64_OP_FP or (ops[1].type in (ARM64_OP_IMM, ARM64_OP_CIMM) and vreg(names[0] or "")):
            val = ops[1].fp if ops[1].type == ARM64_OP_FP else float(ops[1].imm)
            if d.startswith("v"):
                v = varr(d)
                if v is None or v[1] == "idx":
                    raise Unimpl("fmov vec imm")
                n, lanes, es = v
                ft = "float" if es == 32 else "double"
                return [f"{{ vreg_t r_ = {{0}}; for (int i = 0; i < {lanes}; i++) r_.{LANE_F[es]}[i] = ({ft}){val!r}; c->v[{n}] = r_; }}"]
            return [self.fw(names[0], f"{val!r}")]
        if d.startswith("v") or toks[1].startswith("v"):
            # fmov x0, v0.d[1] / fmov v0.d[1], x0
            v = varr(d) or varr(toks[1])
            if d.startswith("v"):
                return [f"c->v[{v[0]}].d[{v[3]}] = {R(toks[1])};"]
            return [W(d, f"c->v[{v[0]}].d[{v[3]}]")]
        gd, gs = gpr(names[0]), gpr(names[1])
        if gd and not gs:
            n, k = vreg(names[1])
            return [W(names[0], f"c->v[{n}].{'s' if k == 's' else 'd'}[0]")]
        if gs and not gd:
            n, k = vreg(names[0])
            if k == "s":
                return [f"c->v[{n}].d[1] = 0; c->v[{n}].d[0] = (uint32_t){R(names[1])};"]
            return [f"c->v[{n}].d[1] = 0; c->v[{n}].d[0] = {R(names[1])};"]
        dn, dk = vreg(names[0])
        sn, sk = vreg(names[1])
        if dk == "s":
            return [f"c->v[{dn}].d[0] = c->v[{sn}].s[0]; c->v[{dn}].d[1] = 0;"]
        return [f"c->v[{dn}].d[0] = c->v[{sn}].d[0]; c->v[{dn}].d[1] = 0;"]

    # ================================================================ SIMD (vectors)
    def vtoks(self, toks, n):
        vs = [varr(t) for t in toks[:n]]
        if any(v is None for v in vs):
            raise Unimpl("vector operand")
        return vs

    def lanes_loop(self, d, lanes, body):
        """body uses i; writes r_; zero the upper half for 64-bit arrangements."""
        return [f"{{ vreg_t r_ = {{0}}; for (int i = 0; i < {lanes}; i++) {{ {body} }} c->v[{d}] = r_; }}"]

    def vbin(self, ins, toks, op):
        (d, ln, es), (n, _, _), (m, _, _) = self.vtoks(toks, 3)
        L = LANE[es]
        return self.lanes_loop(d, ln, f"r_.{L}[i] = c->v[{n}].{L}[i] {op} c->v[{m}].{L}[i];")

    def vlogic(self, ins, toks, op, invert):
        (d, ln, es), (n, _, _), (m, _, _) = self.vtoks(toks, 3)
        words = 2 if ln * es == 128 else 1
        inv = "~" if invert else ""
        return self.lanes_loop(d, words, f"r_.d[i] = c->v[{n}].d[i] {op} {inv}c->v[{m}].d[i];")

    def vun(self, ins, toks, kind):
        (d, ln, es), (n, _, _) = self.vtoks(toks, 2)
        L, LS = LANE[es], LANE_S[es]
        if kind == "not":
            words = 2 if ln * es == 128 else 1
            return self.lanes_loop(d, words, f"r_.d[i] = ~c->v[{n}].d[i];")
        if kind == "neg":
            return self.lanes_loop(d, ln, f"r_.{L}[i] = 0 - c->v[{n}].{L}[i];")
        if kind == "abs":
            return self.lanes_loop(d, ln, f"r_.{LS}[i] = c->v[{n}].{LS}[i] < 0 ? -c->v[{n}].{LS}[i] : c->v[{n}].{LS}[i];")
        raise Unimpl("vun")

    def i_abs(self, a, ins, ops, names, toks):
        return self.vun(ins, toks, "abs")

    def vfbin(self, ins, toks, op):
        (d, ln, es), (n, _, _), (m, _, _) = self.vtoks(toks, 3)
        L = LANE_F[es]
        return self.lanes_loop(d, ln, f"r_.{L}[i] = c->v[{n}].{L}[i] {op} c->v[{m}].{L}[i];")

    def vfun(self, ins, toks, fn):
        (d, ln, es), (n, _, _) = self.vtoks(toks, 2)
        L = LANE_F[es]
        if fn == "-":
            return self.lanes_loop(d, ln, f"r_.{L}[i] = -c->v[{n}].{L}[i];")
        f = fn + ("f" if es == 32 else "")
        return self.lanes_loop(d, ln, f"r_.{L}[i] = {f}(c->v[{n}].{L}[i]);")

    def vfelem(self, ins, toks, kind):
        (d, ln, es), (n, _, _) = self.vtoks(toks, 2)
        e = varr(toks[2])
        L = LANE_F[es]
        if kind == "mul":
            return self.lanes_loop(d, ln, f"r_.{L}[i] = c->v[{n}].{L}[i] * c->v[{e[0]}].{L}[{e[3]}];")
        if kind == "mla":
            f = "fmaf" if es == 32 else "fma"
            return self.lanes_loop(d, ln, f"r_.{L}[i] = {f}(c->v[{n}].{L}[i], c->v[{e[0]}].{L}[{e[3]}], c->v[{d}].{L}[i]);")
        raise Unimpl("vfelem")

    def i_fmla(self, a, ins, ops, names, toks):
        if not toks[0].startswith("v"):
            e = varr(toks[2])
            f = "fmaf" if e[2] == 32 else "fma"
            return [self.fw(toks[0], f"{f}({self.fv(toks[1])}, c->v[{e[0]}].{LANE_F[e[2]]}[{e[3]}], {self.fv(toks[0])})")]
        if "[" in toks[2]:
            return self.vfelem(ins, toks, "mla")
        (d, ln, es), (n, _, _), (m, _, _) = self.vtoks(toks, 3)
        L = LANE_F[es]
        f = "fmaf" if es == 32 else "fma"
        return self.lanes_loop(d, ln, f"r_.{L}[i] = {f}(c->v[{n}].{L}[i], c->v[{m}].{L}[i], c->v[{d}].{L}[i]);")

    def i_mla(self, a, ins, ops, names, toks):
        (d, ln, es), (n, _, _), (m, _, _) = self.vtoks(toks, 3)
        L = LANE[es]
        return self.lanes_loop(d, ln, f"r_.{L}[i] = c->v[{d}].{L}[i] + c->v[{n}].{L}[i] * c->v[{m}].{L}[i];")

    def vmovi(self, ins, toks, kind="movi"):
        v = varr(toks[0])
        if v is None:
            # movi d0, #0xff00ff... (64-bit scalar)
            n, k = vreg(toks[0])
            imm = imm_of(toks[1])
            return [f"c->v[{n}].d[0] = {imm:#x}ull; c->v[{n}].d[1] = 0;"]
        d, ln, es = v
        imm = imm_of(toks[1].split()[0]) if not toks[1].startswith("#0x") or len(toks[1]) < 20 else int(toks[1][1:], 16)
        sh = 0
        msl = False
        if len(toks) > 2:
            m = re.match(r"(lsl|msl)\s*#(\d+)", toks[2])
            if not m:
                raise Unimpl("movi shift")
            sh = int(m.group(2))
            msl = m.group(1) == "msl"
        L = LANE[es]
        if es == 64 and ln == 2 and imm > 0xff:
            val = f"{imm:#x}ull"
        else:
            val = imm << sh
            if msl:
                val |= (1 << sh) - 1
            val = f"{val:#x}ull"
        if kind == "movi":
            return self.lanes_loop(d, ln, f"r_.{L}[i] = {val};")
        if kind == "mvni":
            return self.lanes_loop(d, ln, f"r_.{L}[i] = ~{val};")
        if kind == "bic":
            return self.lanes_loop(d, ln, f"r_.{L}[i] = c->v[{d}].{L}[i] & ~{val};")
        if kind == "orr":
            return self.lanes_loop(d, ln, f"r_.{L}[i] = c->v[{d}].{L}[i] | {val};")
        raise Unimpl("movi kind")

    def i_movi(self, a, ins, ops, names, toks):
        return self.vmovi(ins, toks, "movi")

    def i_mvni(self, a, ins, ops, names, toks):
        return self.vmovi(ins, toks, "mvni")

    def vmov(self, a, ins, ops, names, toks):
        d = varr(toks[0])
        s = varr(toks[1]) if toks[1].startswith("v") else None
        if d and d[1] != "idx" and s and s[1] != "idx":       # mov v0.16b, v1.16b
            words = 2 if d[1] * d[2] == 128 else 1
            return self.lanes_loop(d[0], words, f"r_.d[i] = c->v[{s[0]}].d[i];")
        if d and d[1] == "idx" and s and s[1] == "idx":       # mov v0.s[1], v1.s[0] (ins element)
            L = LANE[d[2]]
            return [f"c->v[{d[0]}].{L}[{d[3]}] = c->v[{s[0]}].{L}[{s[3]}];"]
        if d and d[1] == "idx" and gpr(toks[1]):              # mov v0.s[1], w0 (ins general)
            L = LANE[d[2]]
            return [f"c->v[{d[0]}].{L}[{d[3]}] = {R(toks[1])};"]
        if gpr(toks[0]) and s and s[1] == "idx":              # mov w0, v0.s[1] (umov)
            L = LANE[s[2]]
            return [W(toks[0], f"c->v[{s[0]}].{L}[{s[3]}]")]
        if vreg(toks[0]) and s and s[1] == "idx":             # mov s0, v1.s[1] (dup scalar)
            n, k = vreg(toks[0])
            L = LANE[s[2]]
            return [f"t_ = c->v[{s[0]}].{L}[{s[3]}]; c->v[{n}].d[0] = t_; c->v[{n}].d[1] = 0;"]
        raise Unimpl("vmov form")

    def i_umov(self, a, ins, ops, names, toks):
        s = varr(toks[1])
        return [W(toks[0], f"c->v[{s[0]}].{LANE[s[2]]}[{s[3]}]")]

    def i_smov(self, a, ins, ops, names, toks):
        s = varr(toks[1])
        bits = bits_of(toks[0])
        return [W(toks[0], f"({UT(bits)})({ST(bits)})c->v[{s[0]}].{LANE_S[s[2]]}[{s[3]}]")]

    def i_ins(self, a, ins, ops, names, toks):
        return self.vmov(a, ins, ops, names, toks)

    def i_dup(self, a, ins, ops, names, toks):
        d = varr(toks[0])
        if d is None:   # dup s0, v1.s[1]
            return self.vmov(a, ins, ops, names, toks)
        dn, ln, es = d
        L = LANE[es]
        if gpr(toks[1]):
            return self.lanes_loop(dn, ln, f"r_.{L}[i] = {R(toks[1])};")
        s = varr(toks[1])
        return [f"t_ = c->v[{s[0]}].{L}[{s[3]}];"] + self.lanes_loop(dn, ln, f"r_.{L}[i] = t_;")

    def i_ext(self, a, ins, ops, names, toks):
        (d, ln, es), (n, _, _), (m, _, _) = self.vtoks(toks, 3)
        k = imm_of(toks[3])
        return [f"{{ uint8_t b_[32]; memcpy(b_, &c->v[{n}], 16); memcpy(b_ + {ln}, &c->v[{m}], 16); "
                f"vreg_t r_ = {{0}}; memcpy(&r_, b_ + {k}, {ln}); c->v[{d}] = r_; }}"]

    def i_rev64(self, a, ins, ops, names, toks):
        (d, ln, es), (n, _, _) = self.vtoks(toks, 2)
        L = LANE[es]
        per = 64 // es
        return self.lanes_loop(d, ln, f"r_.{L}[i] = c->v[{n}].{L}[(i / {per}) * {per} + ({per} - 1 - i % {per})];")

    def i_rev32(self, a, ins, ops, names, toks):
        (d, ln, es), (n, _, _) = self.vtoks(toks, 2)
        L = LANE[es]
        per = 32 // es
        return self.lanes_loop(d, ln, f"r_.{L}[i] = c->v[{n}].{L}[(i / {per}) * {per} + ({per} - 1 - i % {per})];")

    def vlong(self, ins, toks, kind):
        """sshll/ushll(2), smull/umull(2), uaddw(2)/saddw/usubw, umlal: widening ops."""
        d = varr(toks[0])
        n = varr(toks[1])
        dn, dln, des = d
        sn, sln, ses = n
        hi = ins.mnemonic.endswith("2")
        off = dln if hi else 0
        Ld, Ls = LANE[des], LANE[ses]
        LSd, LSs = LANE_S[des], LANE_S[ses]
        if kind in ("sshll", "ushll"):
            sh = imm_of(toks[2])
            src = f"c->v[{sn}].{LSs if kind == 'sshll' else Ls}[i + {off}]"
            return self.lanes_loop(dn, dln, f"r_.{LSd if kind == 'sshll' else Ld}[i] = ({'int64_t' if kind == 'sshll' else 'uint64_t'}){src} << {sh};")
        m = varr(toks[2])
        if kind in ("smull", "umull"):
            L = LSs if kind == "smull" else Ls
            Ldst = LSd if kind == "smull" else Ld
            T = "int64_t" if kind == "smull" else "uint64_t"
            return self.lanes_loop(dn, dln, f"r_.{Ldst}[i] = ({T})c->v[{sn}].{L}[i + {off}] * ({T})c->v[{m[0]}].{L}[i + {off}];")
        if kind == "umlal":
            return self.lanes_loop(dn, dln, f"r_.{Ld}[i] = c->v[{dn}].{Ld}[i] + (uint64_t)c->v[{sn}].{Ls}[i + {off}] * (uint64_t)c->v[{m[0]}].{Ls}[i + {off}];")
        if kind in ("uaddw", "usubw", "saddw"):
            mL = LANE_S[m[2]] if kind == "saddw" else LANE[m[2]]
            op = "-" if kind == "usubw" else "+"
            dl = LSd if kind == "saddw" else Ld
            return self.lanes_loop(dn, dln, f"r_.{dl}[i] = c->v[{sn}].{dl}[i] {op} c->v[{m[0]}].{mL}[i + {off}];")
        raise Unimpl("vlong")

    def i_sshll(self, a, ins, ops, names, toks):
        return self.vlong(ins, toks, "sshll")

    i_sshll2 = i_sshll

    def i_ushll(self, a, ins, ops, names, toks):
        return self.vlong(ins, toks, "ushll")

    i_ushll2 = i_ushll

    def i_sxtl(self, a, ins, ops, names, toks):
        return self.vlong(ins, toks + ["#0"], "sshll")

    def i_uxtl(self, a, ins, ops, names, toks):
        return self.vlong(ins, toks + ["#0"], "ushll")

    def i_smull2(self, a, ins, ops, names, toks):
        return self.vlong(ins, toks, "smull")

    def i_umlal(self, a, ins, ops, names, toks):
        return self.vlong(ins, toks, "umlal")

    def i_uaddw(self, a, ins, ops, names, toks):
        return self.vlong(ins, toks, "uaddw")

    i_uaddw2 = i_uaddw

    def i_saddw(self, a, ins, ops, names, toks):
        return self.vlong(ins, toks, "saddw")

    def i_usubw(self, a, ins, ops, names, toks):
        return self.vlong(ins, toks, "usubw")

    def vnarrow(self, ins, toks, kind):
        d = varr(toks[0])
        n = varr(toks[1])
        dn, dln, des = d
        hi = ins.mnemonic.endswith("2")
        sn, sln, ses = n
        Ld, Ls = LANE[des], LANE[ses]
        keep = f"c->v[{dn}]" if hi else "(vreg_t){0}"
        off = sln if hi else 0
        if kind == "xtn":
            expr = f"c->v[{sn}].{Ls}[i]"
        elif kind == "shrn":
            expr = f"c->v[{sn}].{Ls}[i] >> {imm_of(toks[2])}"
        elif kind == "fcvtn":
            expr = f"(float)c->v[{sn}].df[i]"
            return [f"{{ vreg_t r_ = {keep}; for (int i = 0; i < {sln}; i++) r_.f[i + {off}] = {expr}; c->v[{dn}] = r_; }}"]
        else:
            raise Unimpl("narrow")
        return [f"{{ vreg_t r_ = {keep}; for (int i = 0; i < {sln}; i++) r_.{Ld}[i + {off}] = {expr}; c->v[{dn}] = r_; }}"]

    def i_xtn(self, a, ins, ops, names, toks):
        return self.vnarrow(ins, toks, "xtn")

    def i_shrn(self, a, ins, ops, names, toks):
        return self.vnarrow(ins, toks, "shrn")

    def i_fcvtn(self, a, ins, ops, names, toks):
        return self.vnarrow(ins, toks, "fcvtn")

    i_fcvtn2 = i_fcvtn

    def i_fcvtl(self, a, ins, ops, names, toks):
        d = varr(toks[0])
        n = varr(toks[1])
        off = 2 if ins.mnemonic.endswith("2") else 0
        return self.lanes_loop(d[0], 2, f"r_.df[i] = (double)c->v[{n[0]}].f[i + {off}];")

    i_fcvtl2 = i_fcvtl

    def vshift_imm(self, ins, toks, kind):
        (d, ln, es), (n, _, _) = self.vtoks(toks, 2)
        sh = imm_of(toks[2])
        L, LS = LANE[es], LANE_S[es]
        if kind == "shl":
            return self.lanes_loop(d, ln, f"r_.{L}[i] = c->v[{n}].{L}[i] << {sh};")
        if kind == "sshr":
            return self.lanes_loop(d, ln, f"r_.{LS}[i] = c->v[{n}].{LS}[i] >> {sh};")
        if kind == "ushr":
            return self.lanes_loop(d, ln, f"r_.{L}[i] = {'0' if sh >= es else f'c->v[{n}].{L}[i] >> {sh}'};")
        if kind == "usra":
            return self.lanes_loop(d, ln, f"r_.{L}[i] = c->v[{d}].{L}[i] + ({'0' if sh >= es else f'c->v[{n}].{L}[i] >> {sh}'});")
        raise Unimpl("vshift")

    def i_shl(self, a, ins, ops, names, toks):
        if not toks[0].startswith("v"):
            n, k = vreg(toks[0])
            s = vreg(toks[1])
            return [f"c->v[{n}].d[0] = c->v[{s[0]}].d[0] << {imm_of(toks[2])}; c->v[{n}].d[1] = 0;"]
        return self.vshift_imm(ins, toks, "shl")

    def i_sshr(self, a, ins, ops, names, toks):
        return self.vshift_imm(ins, toks, "sshr")

    def i_ushr(self, a, ins, ops, names, toks):
        if not toks[0].startswith("v"):
            n, k = vreg(toks[0])
            s = vreg(toks[1])
            return [f"c->v[{n}].d[0] = c->v[{s[0]}].d[0] >> {imm_of(toks[2])}; c->v[{n}].d[1] = 0;"]
        return self.vshift_imm(ins, toks, "ushr")

    def i_usra(self, a, ins, ops, names, toks):
        return self.vshift_imm(ins, toks, "usra")

    def i_ushl(self, a, ins, ops, names, toks):
        (d, ln, es), (n, _, _), (m, _, _) = self.vtoks(toks, 3)
        L, LS = LANE[es], LANE_S[es]
        return self.lanes_loop(d, ln, f"{{ int s_ = (int8_t)c->v[{m}].{L}[i]; r_.{L}[i] = s_ >= {es} || s_ <= -{es} ? 0 : s_ >= 0 ? c->v[{n}].{L}[i] << s_ : c->v[{n}].{L}[i] >> -s_; }}")

    def i_sshl(self, a, ins, ops, names, toks):
        (d, ln, es), (n, _, _), (m, _, _) = self.vtoks(toks, 3)
        L, LS = LANE[es], LANE_S[es]
        return self.lanes_loop(d, ln, f"{{ int s_ = (int8_t)c->v[{m}].{L}[i]; r_.{LS}[i] = s_ >= {es} ? 0 : s_ <= -{es} ? (c->v[{n}].{LS}[i] < 0 ? -1 : 0) : s_ >= 0 ? (c->v[{n}].{L}[i] << s_) : (c->v[{n}].{LS}[i] >> -s_); }}")

    def vcmp(self, ins, toks, op, signed, fp=False, test=False):
        (d, ln, es), (n, _, _) = self.vtoks(toks, 2)
        L = LANE_F[es] if fp else (LANE_S[es] if signed else LANE[es])
        U = LANE[es]
        if toks[2].startswith("#") or toks[2] == "0" or toks[2].startswith("#0"):
            rhs = "0"
        else:
            m = varr(toks[2])
            rhs = f"c->v[{m[0]}].{L}[i]"
        if test:
            return self.lanes_loop(d, ln, f"r_.{U}[i] = (c->v[{n}].{U}[i] & {rhs.replace('.' + L, '.' + U)}) ? ~0ull : 0;")
        return self.lanes_loop(d, ln, f"r_.{U}[i] = (c->v[{n}].{L}[i] {op} {rhs}) ? ~0ull : 0;")

    def i_cmeq(self, a, ins, ops, names, toks):
        return self.vcmp(ins, toks, "==", False)

    def i_cmgt(self, a, ins, ops, names, toks):
        return self.vcmp(ins, toks, ">", True)

    def i_cmge(self, a, ins, ops, names, toks):
        return self.vcmp(ins, toks, ">=", True)

    def i_cmlt(self, a, ins, ops, names, toks):
        return self.vcmp(ins, toks, "<", True)

    def i_cmhi(self, a, ins, ops, names, toks):
        return self.vcmp(ins, toks, ">", False)

    def i_cmtst(self, a, ins, ops, names, toks):
        return self.vcmp(ins, toks, "&", False, test=True)

    def i_fcmgt(self, a, ins, ops, names, toks):
        return self.vcmp(ins, toks, ">", True, fp=True)

    def i_fcmlt(self, a, ins, ops, names, toks):
        return self.vcmp(ins, toks, "<", True, fp=True)

    def i_bit(self, a, ins, ops, names, toks):
        (d, ln, es), (n, _, _), (m, _, _) = self.vtoks(toks, 3)
        w = 2 if ln * es == 128 else 1
        return self.lanes_loop(d, w, f"r_.d[i] = (c->v[{d}].d[i] & ~c->v[{m}].d[i]) | (c->v[{n}].d[i] & c->v[{m}].d[i]);")

    def i_bsl(self, a, ins, ops, names, toks):
        (d, ln, es), (n, _, _), (m, _, _) = self.vtoks(toks, 3)
        w = 2 if ln * es == 128 else 1
        return self.lanes_loop(d, w, f"r_.d[i] = (c->v[{n}].d[i] & c->v[{d}].d[i]) | (c->v[{m}].d[i] & ~c->v[{d}].d[i]);")

    def vperm(self, ins, toks, kind):
        (d, ln, es), (n, _, _), (m, _, _) = self.vtoks(toks, 3)
        L = LANE[es]
        h = ln // 2
        if kind == "uzp1":
            body = f"r_.{L}[i] = i < {h} ? c->v[{n}].{L}[2 * i] : c->v[{m}].{L}[2 * (i - {h})];"
        elif kind == "uzp2":
            body = f"r_.{L}[i] = i < {h} ? c->v[{n}].{L}[2 * i + 1] : c->v[{m}].{L}[2 * (i - {h}) + 1];"
        elif kind == "trn1":
            body = f"r_.{L}[i] = (i & 1) ? c->v[{m}].{L}[i - 1] : c->v[{n}].{L}[i];"
        elif kind == "trn2":
            body = f"r_.{L}[i] = (i & 1) ? c->v[{m}].{L}[i] : c->v[{n}].{L}[i + 1];"
        elif kind == "zip1":
            body = f"r_.{L}[i] = (i & 1) ? c->v[{m}].{L}[i / 2] : c->v[{n}].{L}[i / 2];"
        elif kind == "zip2":
            body = f"r_.{L}[i] = (i & 1) ? c->v[{m}].{L}[{h} + i / 2] : c->v[{n}].{L}[{h} + i / 2];"
        else:
            raise Unimpl("perm")
        return self.lanes_loop(d, ln, body)

    def i_uzp1(self, a, ins, ops, names, toks):
        return self.vperm(ins, toks, "uzp1")

    def i_uzp2(self, a, ins, ops, names, toks):
        return self.vperm(ins, toks, "uzp2")

    def i_trn1(self, a, ins, ops, names, toks):
        return self.vperm(ins, toks, "trn1")

    def i_trn2(self, a, ins, ops, names, toks):
        return self.vperm(ins, toks, "trn2")

    def i_zip1(self, a, ins, ops, names, toks):
        return self.vperm(ins, toks, "zip1")

    def i_zip2(self, a, ins, ops, names, toks):
        return self.vperm(ins, toks, "zip2")

    def i_smax(self, a, ins, ops, names, toks):
        (d, ln, es), (n, _, _), (m, _, _) = self.vtoks(toks, 3)
        L = LANE_S[es]
        return self.lanes_loop(d, ln, f"r_.{L}[i] = c->v[{n}].{L}[i] > c->v[{m}].{L}[i] ? c->v[{n}].{L}[i] : c->v[{m}].{L}[i];")

    def i_addp(self, a, ins, ops, names, toks):
        if not toks[0].startswith("v"):   # addp d0, v1.2d
            n, k = vreg(toks[0])
            s = varr(toks[1])
            return [f"c->v[{n}].d[0] = c->v[{s[0]}].d[0] + c->v[{s[0]}].d[1]; c->v[{n}].d[1] = 0;"]
        (d, ln, es), (n, _, _), (m, _, _) = self.vtoks(toks, 3)
        L = LANE[es]
        h = ln // 2
        return self.lanes_loop(d, ln, f"r_.{L}[i] = i < {h} ? c->v[{n}].{L}[2*i] + c->v[{n}].{L}[2*i+1] : c->v[{m}].{L}[2*(i-{h})] + c->v[{m}].{L}[2*(i-{h})+1];")

    def vreduce(self, ins, toks, kind):
        dn, dk = vreg(toks[0])
        s = varr(toks[1])
        sn, ln, es = s
        L, LS = LANE[es], LANE_S[es]
        if kind == "addv":
            body = f"acc_ += c->v[{sn}].{L}[i];"
            T, init, out = "uint64_t", "0", f"(uint{es}_t)acc_"
        elif kind == "uaddlv":
            body = f"acc_ += c->v[{sn}].{L}[i];"
            T, init, out = "uint64_t", "0", "acc_"
        elif kind == "smaxv":
            body = f"if (c->v[{sn}].{LS}[i] > acc_) acc_ = c->v[{sn}].{LS}[i];"
            T, init, out = "int64_t", f"c->v[{sn}].{LS}[0]", f"(uint{es}_t)acc_"
        else:
            raise Unimpl("reduce")
        return [f"{{ {T} acc_ = {init}; for (int i = 0; i < {ln}; i++) {{ {body} }} "
                f"c->v[{dn}].d[0] = (uint64_t)({out}); c->v[{dn}].d[1] = 0; }}"]

    def i_addv(self, a, ins, ops, names, toks):
        return self.vreduce(ins, toks, "addv")

    def i_uaddlv(self, a, ins, ops, names, toks):
        return self.vreduce(ins, toks, "uaddlv")

    def i_smaxv(self, a, ins, ops, names, toks):
        return self.vreduce(ins, toks, "smaxv")

    def i_cnt(self, a, ins, ops, names, toks):
        (d, ln, es), (n, _, _) = self.vtoks(toks, 2)
        return self.lanes_loop(d, ln, f"r_.b[i] = (uint8_t)__builtin_popcount(c->v[{n}].b[i]);")

    def i_shll(self, a, ins, ops, names, toks):
        d = varr(toks[0])
        n = varr(toks[1])
        Ld, Ls = LANE[d[2]], LANE[n[2]]
        off = d[1] if ins.mnemonic.endswith("2") else 0
        return self.lanes_loop(d[0], d[1], f"r_.{Ld}[i] = (uint64_t)c->v[{n[0]}].{Ls}[i + {off}] << {n[2]};")

    def vcvt_fp(self, ins, toks, signed):
        (d, ln, es), (n, _, _) = self.vtoks(toks, 2)
        L = LANE_F[es]
        src = LANE_S[es] if signed else LANE[es]
        ft = "float" if es == 32 else "double"
        div = ""
        if len(toks) > 2 and toks[2].startswith("#"):  # fixed point: divide by 2^fbits after the convert
            div = f" / {float(1 << int(toks[2][1:], 0))!r}{'f' if es == 32 else ''}"
        return self.lanes_loop(d, ln, f"r_.{L}[i] = ({ft})c->v[{n}].{src}[i]{div};")

    def vfcvt_int(self, ins, toks, mode, signed):
        (d, ln, es), (n, _, _) = self.vtoks(toks, 2)
        L = LANE_F[es]
        fn = f"FCVT{'S' if signed else 'U'}{es}_{es}"
        dst = LANE_S[es] if signed else LANE[es]
        val = f"c->v[{n}].{L}[i]"
        if len(toks) > 2 and toks[2].startswith("#"):  # fixed point: scale by 2^fbits first (exact)
            if mode:
                raise Unimpl("fixed-point vector fcvt with rounding mode")
            val = f"({val} * {float(1 << int(toks[2][1:], 0))!r}{'f' if es == 32 else ''})"
        inner = f"{mode}({val})" if mode else val
        return self.lanes_loop(d, ln, f"r_.{dst}[i] = {fn}({inner});")

    # structure loads/stores
    def vlist(self, ins):
        m = re.match(r"\{([^}]*)\}(\[(\d+)\])?", ins.op_str)
        regs = [t.strip() for t in m.group(1).split(",")]
        out = []
        for t in regs:
            mm = re.fullmatch(r"v(\d+)\.(\d*)([bhsd])", t)
            if not mm:
                raise Unimpl("vlist")
            out.append((int(mm.group(1)), mm.group(2), mm.group(3)))
        lane = int(m.group(3)) if m.group(3) else None
        return out, lane

    def ldst_struct(self, ins, ops, kind, nregs, store, replicate=False):
        regs, lane = self.vlist(ins)
        memop = [o for o in ops if o.type == ARM64_OP_MEM][0]
        base = ins.reg_name(memop.mem.base)
        post = self.post_amount(ins) if ins.writeback else None
        es = {"b": 1, "h": 2, "s": 4, "d": 8}[regs[0][2]]
        stm = [f"a_ = {R(base)};"]
        if lane is not None or regs[0][1] == "":
            # single structure to/from one lane (or ld1r replicate)
            lane = lane or 0
            for k, (n, _, t) in enumerate(regs):
                L = LANE[es * 8]
                if store:
                    stm.append(f"ST{es * 8}(a_ + {k * es}, c->v[{n}].{L}[{lane}]);")
                else:
                    stm.append(f"c->v[{n}].{L}[{lane}] = LD{es * 8}(a_ + {k * es});")
        elif replicate:
            n, cnt, t = regs[0]
            L = LANE[es * 8]
            stm.append(f"{{ vreg_t r_ = {{0}}; uint64_t v_ = LD{es * 8}(a_); for (int i = 0; i < {cnt}; i++) r_.{L}[i] = v_; c->v[{n}] = r_; }}")
        else:
            cnt = int(regs[0][1])
            L = LANE[es * 8]
            if kind == 1:
                # consecutive registers, consecutive memory
                for k, (n, c_, t) in enumerate(regs):
                    for i in range(cnt):
                        if store:
                            stm.append(f"ST{es * 8}(a_ + {(k * cnt + i) * es}, c->v[{n}].{L}[{i}]);")
                        else:
                            stm.append(f"c->v[{n}].{L}[{i}] = LD{es * 8}(a_ + {(k * cnt + i) * es});")
                if not store and cnt * es == 8:
                    stm += [f"c->v[{n}].d[1] = 0;" for n, _, _ in regs]
            else:
                # interleaved: element i of register k at (i * nregs + k)
                for i in range(cnt):
                    for k, (n, c_, t) in enumerate(regs):
                        off = (i * len(regs) + k) * es
                        if store:
                            stm.append(f"ST{es * 8}(a_ + {off}, c->v[{n}].{L}[{i}]);")
                        else:
                            stm.append(f"c->v[{n}].{L}[{i}] = LD{es * 8}(a_ + {off});")
                if not store and cnt * es == 8:
                    stm += [f"c->v[{n}].d[1] = 0;" for n, _, _ in regs]
        if post:
            stm.append(W(base, f"{R(base)} + {post}"))
        return stm

    def i_ld1(self, a, ins, ops, names, toks):
        return self.ldst_struct(ins, ops, 1, None, False)

    def i_st1(self, a, ins, ops, names, toks):
        return self.ldst_struct(ins, ops, 1, None, True)

    def i_ld1r(self, a, ins, ops, names, toks):
        return self.ldst_struct(ins, ops, 1, None, False, replicate=True)

    def i_ld2(self, a, ins, ops, names, toks):
        return self.ldst_struct(ins, ops, 2, 2, False)

    def i_st2(self, a, ins, ops, names, toks):
        return self.ldst_struct(ins, ops, 2, 2, True)

    def i_st3(self, a, ins, ops, names, toks):
        return self.ldst_struct(ins, ops, 3, 3, True)

    def i_ld4(self, a, ins, ops, names, toks):
        return self.ldst_struct(ins, ops, 4, 4, False)

    def i_st4(self, a, ins, ops, names, toks):
        return self.ldst_struct(ins, ops, 4, 4, True)


# memory handlers generated from the tables
def _mk_ld(kind):
    def h(self, a, ins, ops, names, toks):
        return self.ldst(ins, ops, names, False, kind)
    return h


def _mk_st(size):
    def h(self, a, ins, ops, names, toks):
        return self.ldst(ins, ops, names, True, size)
    return h


for _m, _k in Gen.LD.items():
    setattr(Gen, "i_" + _m, _mk_ld(_k))
for _m, _k in Gen.STR.items():
    setattr(Gen, "i_" + _m, _mk_st(_k))


def main():
    if len(sys.argv) != 5:
        sys.exit(__doc__)
    so, ftsv, jt, out = sys.argv[1:]
    os.makedirs(out, exist_ok=True)
    g = Gen(so, ftsv, jt)
    g.start_set = set(g.starts)
    per_file = 150
    protos = []
    files = 0
    for k0 in range(0, len(g.starts), per_file):
        chunk = []
        for k in range(k0, min(k0 + per_file, len(g.starts))):
            chunk.append(g.gen_function(k))
        with open(os.path.join(out, f"funcs_{files:03d}.c"), "w") as fh:
            fh.write('#include "ffd_rt.h"\n#include "funcs.h"\n\n' + "\n\n".join(chunk) + "\n")
        files += 1
    for s in g.starts:
        protos.append(f"void f_{s:x}(ctx_t *c);")
    plt_funcs = sorted(g.plt.items())
    with open(os.path.join(out, "funcs.h"), "w") as fh:
        fh.write("#pragma once\n#include \"ffd_rt.h\"\n" + "\n".join(protos) + "\n")
        if COVERAGE:
            fh.write("extern uint64_t g_cov_fn[], g_cov_bb[];\n")
        for name in sorted(g.imports_used | {p[1] for _, p in plt_funcs if p[0] == "import"}):
            fh.write(f"void imp_{name}(ctx_t *c);\n")
    with open(os.path.join(out, "functable.c"), "w") as fh:
        fh.write('#include "ffd_rt.h"\n#include "funcs.h"\n\nconst func_entry_t g_functable[] = {\n')
        for s in g.starts:
            fh.write(f"    {{{s:#x}, f_{s:x}}},\n")
        fh.write("};\nconst size_t g_functable_len = sizeof(g_functable) / sizeof(g_functable[0]);\n\n")
        # PLT entries reached through function pointers (rare) resolve to the same targets
        fh.write("const plt_entry_t g_plttable[] = {\n")
        for addr, p in plt_funcs:
            fn = f"f_{p[1]:x}" if p[0] == "func" else f"imp_{p[1]}"
            fh.write(f"    {{{addr:#x}, {fn}, \"{p[2]}\"}},\n")
        fh.write("};\nconst size_t g_plttable_len = sizeof(g_plttable) / sizeof(g_plttable[0]);\n")
    if COVERAGE:  # counters + table: function (offset, size, first block, block count), block offsets
        with open(os.path.join(out, "cov.c"), "w") as fh:
            fh.write('#include "ffd_rt.h"\n#include "funcs.h"\n\n')
            fh.write(f"uint64_t g_cov_fn[{len(g.cov_fns)}], g_cov_bb[{len(g.cov_bbs) or 1}];\n")
            fh.write(f"const size_t g_cov_nfn = {len(g.cov_fns)}, g_cov_nbb = {len(g.cov_bbs)};\n")
            fh.write("const uint32_t g_cov_fn_tab[][4] = {\n")
            fh.write("".join(f"    {{{a:#x}, {b}, {c_}, {d}}},\n" for a, b, c_, d in g.cov_fns))
            fh.write("};\nconst uint32_t g_cov_bb_tab[] = {\n")
            fh.write("".join(f"    {a:#x},\n" for a in g.cov_bbs) or "    0,\n")
            fh.write("};\n")
    imports = sorted({p[1] for _, p in plt_funcs if p[0] == "import"})
    with open(os.path.join(out, "imports.txt"), "w") as fh:
        fh.write("\n".join(imports) + "\n")
    total = sum(g.unimpl.values())
    with open(os.path.join(out, "report.txt"), "w") as fh:
        fh.write(f"functions {len(g.starts)}, files {files}, imports {len(imports)}\n")
        fh.write(f"unimplemented instructions: {total}\n")
        for m, n in g.unimpl.most_common():
            fh.write(f"  {m:10s} {n:6d}   e.g. {g.unimpl_where[m]}\n")
        fh.write(f"unresolved: {len(g.unresolved)}\n")
        for a, why in g.unresolved[:50]:
            fh.write(f"  {a:x} {why}\n")
    print(open(os.path.join(out, "report.txt")).read())


if __name__ == "__main__":
    main()
