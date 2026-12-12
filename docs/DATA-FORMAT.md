# main.obb and its files (1.2.0)

Extract with `tools/obb-extract.py orig/assets/main.obb orig/obb` (add `--list` for the table only).

## Archive (`FFDL`)

Read by `MtxFileManager::CreateFileTable_ModeOnePack` and `OpenFileForResource`. `GameClass::SetFileManager`
/ `GameClass::Initialize` open it with `SetFileInfo_ModeOnePack(name, true, key)`, `key = 0x14`. The key
comes from Java's `GetFileCode()`: the byte sum of `RES_KEY` ("8162547865"). The game reads the pack
through Java's `loadAsset(offset, size)`, not `fopen`.
`MtxFileReader::Read` XORs every byte it reads with the key; the 4-byte magic is stored in the clear
and skipped.

| Offset | Type | |
|---|---|---|
| 0x00 | `"FFDL"` | magic |
| 0x04 | u32 | archive size, 209,495,998. The file is 16 bytes longer: a trailer the game never reads (it holds the full file size, big-endian, at +8). |
| 0x08 | u32 | N = 80 packs |
| 0x0C | u32[N+1] | pack offsets; pack *i* spans `off[i]`..`off[i+1]` |

Pack 0 is the file table:

| Offset (in table) | |
|---|---|
| 0x00 | `"FFDL"` |
| 0x04 | u32 entries offset |
| 0x08 | u32 names offset |
| entries | u32 count (2,533), then 24-byte entries sorted by name; the game binary-searches them with `strcmp` |

Entry: `i32 name_off` (length byte, then the NUL-terminated name, at `names + name_off`),
`i32 size`, `i32 size2` (always equal to size), `i32 pack`, `i32 offset in pack`, `i32 flags` (always 0).
No compression.

## Contents: 2,533 files, 209 MB

| Kind | Files | Header | Notes |
|---|---|---|---|
| Image containers | 1,539 `ICP\0` + 259 `ICP\x01` (`efcimg*`, `fldchr*`, `mon*`, `feimg*`, `sysimg*`, …) | `ICP` + version | Hold PNGs after a small header (`moogle.png` is one: 16 bytes, then a PNG) |
| Image containers | 80 `INP\0` + 23 `INP\x01` (`btlbg*`, some `fldchr*`) | `INP` + version | To do |
| PNG | 236 plain | | |
| Music | 84 `mtxs` | `"mtxs"` + 3 × u32, then Ogg Vorbis | 44.1 kHz stereo. The three numbers are probably loop information (to confirm against `MtxSoundData`). |
| Sound | 177 plain Ogg Vorbis | | |
| Empty | `snd1_0.dat`, `sndc1_0.dat` (0 bytes) | | |
| Maps | `mpk*_*.dat`, `mpkh*.dat` | | To do |
| Text | `msg0`–`msg15.dat`, `message.dat`, `sysmes.dat`, `system_message.dat`, `dbgmes.dat` | | See below |

All 2,137 embedded PNGs pass their CRC checks. All 261 non-empty `snd*`/`sndc*` files decode cleanly
with ffmpeg (84 after stripping the 16-byte `mtxs` header). The chiptune set is 46 `sndc` files.

## Text and languages

`msg*.dat` are UTF-8 and contain **six languages**: Japanese, English, French, Simplified Chinese,
Traditional Chinese and Korean. There's no German, Italian or Spanish, though the Java side lists those
codes. `sysmes.dat` is Shift-JIS. Control codes look like `<cha<tmp0>>`. The exact record layout is still
to do.

So the bundled fonts are Noto Sans plus Noto Sans CJK JP, SC, TC and KR.

## Outside main.obb (`base.apk` `res/raw/`)

`moogle.png`, `r_chocobo.png`, `person.anmb2` (`loadRawResourceBuffer` 2 / 1 / 0), `language.dat`
(1 byte, `01`), and the dialog sounds `ok.ogg`, `cancel.ogg`, `select.ogg`, `failed.ogg`.
