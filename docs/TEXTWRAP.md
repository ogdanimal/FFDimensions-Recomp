# Wide message text (v0.1.2, BACKLOG #1)

Owner: "fix the text so that it takes advantage and is dynamic of the new screen sizes" (final-boss battle message, text in the left
third). Groundwork: docs/decomp/TEXTWRAP-B50.md (B50). Worker M, 12-13.

## What changed

**Battle bottom message** (battle-script op 0x0f, `StartBottomMessage` 1.2.0 `0x397c48` / 1.1.3 `0x8f184`, `BottomMsgDraw`
`0x3874cc` / `0x815e4`). Its text (system_message section 3) is broken by hand for the 4:3 box and laid out with width -1 (only
the `\n`s break). With a wide box (`ws_ui_dx() > 0`, i.e. widescreen on and the window wider than 4:3; capped at the 16:9 margin
like the box itself):

1. **Reflow** (`src/runtime/textwrap.c` `tw_reflow`, shared): the hand breaks are joined back into running text. Kept: a speaker
   line (ends in `:` / `：`, at most 24 bytes; or followed by a line that opens a quote, which is how ja / zh / ko name the
   speaker: `エルゴ\n「...」`), empty lines. Joins get a space, except next to CJK characters or after a hyphen; the hanging indent
   of continuation lines (U+3000 in Japanese, a space in Korean) is dropped.
2. **Width**: the box's text width `640 + 2dx - 40 - 70` in size-20 units, in both layout calls (`CalcStrLineCount`,
   `CreateStrParseMessage`: they must agree). The game measures with the font's *current* size (`MtxFont+0x10`, a float; 16 at
   that point), not the 20 it draws with, so the width is scaled by `size / 20` and 2 % short (glyph advance rounding).
3. **Draw**: the lines start at the box's left edge + 40 (`x = 40 - dx` instead of 120); the down arrow moves to the box's
   right corner (`580 + dx`), and the text stops 10 short of it.
4. **CJK line starts** (`tw_kinsoku`): the game's CJK wrap breaks between any two characters, so a closing mark could start a line
   (`！！」` alone). After the layout, such a line gets the previous line's last character(s). The longer line is a new block
   from the game's own allocator (`_MALLOC` / `_FREE`: 1.2.0 `0x376514` / `0x376508` via `guest_call`, 1.1.3 `0x763d0` /
   `0x763c0` via `g32_call`): the lines come from a game memory pool (`setMemoryListType(5)`), so host realloc aborts.
5. **Page starts** (`tw_page_pad`): a later speaker line starts a page (4 lines), as it did in the data (French 520: two `Vata :`
   blocks); padding lines are their own `""` blocks (the game frees every line) in a new array, the count updated
   (1.2.0 `+0x7d80` / `+0x7d88`, 1.1.3 `+0x732c` / `+0x7330`).

Hooks: 1.2.0 `ENHANCE_PRE` 0x397c48, 0x397d24, 0x397d50, 0x397d54, 0x38757c, 0x3875b4, 0x3875ec, 0x387624, 0x3876b8
(`tools/recomp/ffdrecomp.py`, `rt_enhance_pre`); 1.1.3 `g32_hook_call` 0x8f18a, 0x8f1e0, 0x8f204, 0x8f208, 0x81696, 0x8174a
(`enhance113.c` `hk_bmsg`, behind `ws_gate`).

**Field / town / event dialogue** (owner 12-13: "I think it all should match"). `FieldClass::SetMessage` 1.2.0 `0x3c45bc` /
1.1.3 `0xade50`, `DrawMessage` / `DrawMessageWindow` / `DrawMessageName` / `DrawMessageText` / `DrawMessageIcon`,
`StartMessageSelect`. With a wide box (same gate as the battle message):

1. **Box**: the message window (80, 480) becomes the battle box's width, `-dx .. 640 + dx` (at 21:9 the frame stops at the 16:9
   width like the battle box, the band behind it reaches the edges). The speaker name box sits at its left, the ▽ 16 from its right
   (`624 + dx`), the clip follows. The Yes / No (and shop) list moves `+dx` (its x is `max(8, 600 - w)`), beside the box's right end.
2. **Width**: `640 + 2dx - 84` (the original 42 margin on each side) in every language: en / fr wrapped at 396, ja / ko had none (-1).
   The font is at its drawing size (20) when SetMessage measures, so no size scaling here. Centred / right-aligned lines use it too.
3. **Reflow and CJK line starts**: `tw_reflow` and `tw_kinsoku` as for the battle message (the lines also come from `_MALLOC`).
4. **Page breaks** (`tw_blank_runs` / `tw_blank_pages`): field text pads its 3-line pages with blank lines (`\n`, spaces, U+3000).
   A blank run that ended on a page start in the original text is dropped and the next line starts a page again; other blank runs
   (spacing inside a page) stay. Not for a message appended to the open one (SetMessage's append flag).
5. **Typing buffer**: the line being typed is copied into a 128-byte stack buffer; on the wide box a Japanese line can be longer,
   so the copy goes to a 1 KiB buffer of ours (1.2.0 `0x3c5680` / `0x3c568c`, 1.1.3 `0xaecd6` / `0xaecf6`).
6. Text x 122 -> `42 - dx` (it is absolute, not relative to the box).

Hooks: 1.2.0 `ENHANCE_PRE` 0x3c46a4, 0x3c46f0, 0x3c4718, 0x3c471c, 0x3c4abc, 0x3c527c, 0x3c535c, 0x3c5398, 0x3c5434, 0x3c548c,
0x3c556c, 0x3c5590, 0x3c5614, 0x3c563c, 0x3c5680, 0x3c568c, 0x3c57d4, 0x3c5818 (`enhance.c` `fm_hook`); 1.1.3 `g32_hook_call`
0xade92, 0xadf12, 0xadf3e, 0xadf70, 0xae27c, entries 0xae950 / 0xaea54 / 0xaee30 / 0xaed74 (x), 0xaea94, 0xaee60, 0xaeae8,
0xaebf2, 0xaec92, 0xaec32, 0xaecd6, 0xaecf6, 0xaed12 (`enhance113.c` `hk_fmsg`). The layout is latched per message (`g_fm_dx`).

**Faces in the message window** (0.9.3, owner 12-25, layout A: "The face sits in the window and the text moves right"; `runtime/dlgfaces.c`,
`fm_hook` / `hk_fmsg`). The art pack's faces (`portraits.h`) for the speaker of a story message:

1. **Who speaks**: a story file entry holds text and speaker name in six languages; the game keeps one. The English names are kept when the
   file is loaded (`LoadMessageData_UTF8` called by `ReadStoryMessageData`: 1.2.0 by the return address `0x3e08d4`, 1.1.3 the one table read
   from offset 0 with 2 strings an entry in 6 languages), before a language pack replaces anything. `SetMessage(0, entry)` gives the entry
   (1.2.0 w28 / w27 at `0x3c46a4`; 1.1.3 `[sp+0x3c]` / `[sp+0x40]` at `0xadf12`). `<chaN>` = `member-NN.png`; any other name by the pack's
   `speakers.txt` (`Name=file.png`); a name in neither (`???`, a townsman, a label such as `Argy 2`) has no face.
2. **Layout** (game units; the window is 480 x 92): the face 86 x 86, 3 from the window's left and top, drawn after the window (at the clip
   hook, 1.2.0 `0x3c548c`, 1.1.3 `0xaeae8`) in the window's own units, so Width, Position and Size move it. The text starts 102 from the
   window's left (16 without a face in the controller look, 42 in the touch look) and its lines are that much shorter.
3. **The wide box**: wrapped as before, at the shorter width.
4. **The old 4:3 box** (ORCH 12-26): the game splits the message at today's width and at the width beside the face (`CalcStrLineCount`).
   The same number of lines: its hand-made breaks and pages stay, split by the game at the new width. More lines: the whole message is
   wrapped by us as in the wide box (`g_fm_keep`, `fm_ours()`).
5. Latched per message; a message that goes on in the open window keeps its face; a changed box or setting wraps the open message again.
6. Off (`dialog_portraits=off`), no pictures, or a speaker without one: no number changes. Battle talk is another window: no face.
7. A second name of a member (`Freyr`, `Dark Knight`) has that member's face, unless `speakers.txt` names another (`dlgfaces.c`).

**Settings > Interface > Dialog windows** (after 0.9.7; both versions; the start values are the window as above, dot for dot). Every number is in
`runtime/talkbox.h`, used by `fm_hook`, `hk_fmsg` and the settings' example:
- `talk_name=inside`: the name is the first line in the window, drawn by us with the game's `DrawString` at the text's clip hook; the game's own
  name box is left out for that draw. `talk_height=low / middle / high` (only then): the top at 284 / 268 / 254, the bottom stays 384; lines
  21 / 24 / 25. A list above such a window has 5 rows at most, the others scroll. Low with a list: no key hints.
- `dialog_portraits=small / medium / large`: 86 / 128 / 160 units (`on` of older files = small).
- `talk_portrait_place=outside`: the face leans out on the left, by 28 / 34 / 66, where there is room (the old 4:3 box; Pixel-perfect with room
  beside the box). Where the window reaches the screen's edge its left side moves in by that much instead; face, text and right side stay.
- Soft edges (`runtime/softface.h`): a face that is larger or outside fades over 6 of the art's 160 pixels where the art touches the edge, never at
  the bottom; a closed gap in the art over the window's border is filled with the window's colour. Made on a copy, the pack's files stay as they are.

TEST: `FFD_TEST_FMSG_SPEAKER` = the speaker's name as the data has it, for every message; `FFD_PORTRAITS_DIR`; the log (`FFD_ENH_LOG`) says
`fm: split into N lines ...` and, in the old box, `fm: a face in the old box: N lines today, M beside the face: ...`.
Checks: `tools/smoke/dialogue-faces.sh` (made-up one-colour faces), `tools/smoke/dialogue-row.sh` (the rows), `tools/ci/talkbox-test.c` (every mix of the settings).

**Korean breaks at spaces** (0.9.2.2, ORCH 12-26: Korean readers expect whole words). The game's break rule follows the font's language
(1.2.0 `MtxFont+0xa0`, 1.1.3 `+0x94`; `CalcWordEnd`): 8 = Korean breaks between any two characters. Where we give a Korean message a width, the
split runs in the Latin mode (1: at spaces and after `-`) and the font's own value is put back right after it:

- Field messages: `fm_word_guard` (it did the same for English / French text with a CJK font), also when an open message is wrapped again.
- The battle's bottom message: set at the first layout call, put back after the second (1.2.0 `0x397d24` / `0x397d54`, 1.1.3 `0x8f1e0` / `0x8f208`).
  A wrapped line no longer starts with the space it was broken at.
- The old 4:3 box has hand-made breaks and no width: unchanged. Japanese and Chinese have no spaces: unchanged.
- Counted over the 7,696 Korean story messages with a model of the split: none gets another page in a box it is shown in.
- Not done: the other boxes (dialogs, descriptions, help). They need a hook in `CalcWordEnd` itself and their own measuring.

**Not changed, on purpose:**
- **Widescreen off, or a window not wider than 4:3**: nothing runs (1.2.0 `g_enh_on` is 0; the gate `ws_ui_dx() > 0`); pixel-identical
  to v0.1.1 in both engines (checked en / ja).
- Other boxes (dialogs, info windows, top message) keep their own widths (B50 section 2).

## Known limits

- An open field message is wrapped again at once when its box gets another width (Settings > Dialog windows, a window resize; `fm_relay`,
  since v0.9.0): the page that holds the first character of the old one stays up, so nothing is skipped (`tw_place`). While a page scrolls it
  waits a few frames. A battle message keeps its layout until the next one.
  Also into and out of a window without side margins (the original box, the game's own line breaks), with its Yes / No list.
- It is measured with the font it is then drawn in (`tw_font_due`, 12-24): a size change of the window makes the game's new font one step after the box, so the
  message waits one draw and is wrapped once, with the new font. The same when the player changes the font with a message open. Up to v0.9.0 it was measured with
  the old one: lines broke a word early or late, nothing was cut. Test: `tools/smoke/message-rewrap.sh`.
- The game's slow typing style (message state 1) is never used: all 7,577 message lines of both versions show the page at once (script byte 3 = 0).
  Forced, the game itself reads one entry past its line list at the end of the text; left alone.
- The text of talks letter by letter (`message_text`: `instant` (default), `slow`, `normal`, `fast` = 15, 30, 60 letters a second) does not use that
  style. The message stays in state 3 with its page laid out and wrapped, and only the letters drawn are counted (`runtime/talktype.h`, by the game's
  clock). First made for 1.1.3 in pull request 33 (`hk_ty_move`, `ty_line`): MoveMessage is held until the last letter; a key or a tap shows the rest of
  the page and goes no further. 1.2.0 (`tt_draw`, `tt_line`) needs no hook of its own there: state 3 looks at no key while its step counter (+0x360) is
  below 2, so the counter is set back while letters come. The press is read in each step (`rt_talk_step`), before the game takes a tap away. A page that scrolls out stays whole. At once as before: messages that close or turn by
  themselves, and questions (flag 8), because their Yes / No list takes Confirm from the first tick. Checks: `tools/ci/talktype-test.c`,
  `tools/smoke/talk-text.sh`.
- Kinsoku covers line starts with closing marks / small kana / `ー` and line ends with opening brackets, one move per line.
- W's Spanish strings (English column) go through the same reflow: check with W's pack.

## Tests (Mac, 12-13)

Field dialogue: test hooks `FFD_TEST_FMSG_FILE=path` (every field message shows the file's text; a first line `@Name` = the speaker)
and `FFD_TEST_FIELD_NARROW=1` (the old box, for before shots). Text: the Gypsy, msg4 665 (the longest line with a speaker; ja has a
blank-line page break). Both engines, 16:9 1280x720 and 21:9 2560x1080, en / ja / fr; the inn (yn505) Yes / No at 16:9 and 21:9;
the Moogle (div902) real text: ja pages as in the original (「...」 page 1, さあ... page 2). Widescreen off: Moogle ja, both engines,
pixel-identical to v0.1.1. Smoke unchanged (both engines). Owner sheet: scratch fd/field-dialogue-compare.png.
Known: a wide Japanese line can leave a short last line (`ぞ」`, the game's own wrap); the shop list's button bar covers a third line
on the last page as before.

Battle message:

Test hook `FFD_TEST_BMSG_FILE=path` (test builds' `test_getenv`): every battle message shows that file's text (the reflow and the
widths still apply). Texts: system_message section 3, the longest per language (en 253, fr 520 with two speakers, ja / ko 617).
- 1.2.0 and 1.1.3, 16:9 1280x720 and 21:9 2560x1080: en / fr / ja / ko wrap inside the box, no line past the arrow, `か！！」`
  instead of `！！」` alone, the second French speaker at the top of page 2; the two engines draw the same.
- Real battles: Soldier 0:156, Drake 1:50, Nil 12:12 (560 "Jinnai: Matoya, you saved me..." now one line).
- Widescreen off: 1.2.0 and 1.1.3 pixel-identical to the v0.1.1 release app.
- Standard smoke vs v0.1.1 (16:9): only 03 / 04 (the battle message) differ (~1 % of pixels), battle logs identical, both engines.
