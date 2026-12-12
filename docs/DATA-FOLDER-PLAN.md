# User-chosen data folder (plan, worker M, 2026-12-11; nothing built yet)

Owner 12-11: "allow the user to create or move the app folder wherever they want". This is the design to agree on before building
(M: core `datadir.c` + Android; W: the desktop picker and the Windows / Linux tests). Owner choices are marked **[choice]**, with a recommendation.

## What the data folder is today

One root per install (`datadir.c`): desktop `SDL_GetPrefPath(NULL, "FFDimensions")` (Mac `~/Library/Application Support/FFDimensions`,
Windows `%APPDATA%\FFDimensions`, Linux `~/.local/share/FFDimensions`), or `FFD_DATA_DIR`. Android: the app-private files folder
(`/data/data/<pkg>/files`, deleted on uninstall). Inside:

| item | size | moves |
|---|---|---|
| `config.txt` (imported versions, last version) | bytes | yes |
| `settings.ini` (both versions) | bytes | yes |
| `saves/` (the shared save, `.bak`, `.before-import`, `.from-<v>`, `ffl.bin`) | < 1 MB | yes |
| `v120/game/`, `v113/game/` (the imported game files) | ~210 MB each | yes |
| `v113/jit-warm.blocks` (1.1.3 JIT warm list) | small | yes (it is rebuilt if missing) |
| `import/` (save import, 12-11) | - | yes (it is part of the root) |

Everything under the root moves as one tree. Nothing else is kept elsewhere, apart from the pointer below.

## The pointer

`<default root>/datafolder.txt`: one line, the absolute path of the chosen root. `datadir_open()` resolves it:
`FFD_DATA_DIR` (override, as today) > pointer > default. The default root keeps only the pointer once the data has moved.
Writing the pointer: tmp + rename, as `config.txt`.

## Desktop (Windows / Linux / Mac)

- F1 row **"Data folder: <path>"** with **Move...**: `SDL_ShowOpenFolderDialog` (the system picker can also create a new folder).
  The chosen folder must be empty or hold an FFDimensions root (`config.txt`): then it is **used as is** (switch, no copy), so a second
  computer or a reinstall can point at an existing folder.
- **Move = crash-safe copy**: copy the tree into `<new>/.ffd-moving/`, verify (size + SHA-256 per file), rename `.ffd-moving` -> the
  final names, write the pointer, then delete the old tree. A crash before the pointer is written leaves the old root in use and a
  `.ffd-moving` that the next Move removes. A crash after it leaves an old copy that the next start deletes (logged). One log line per step.
- Free space is checked first (the tree size + 10 %). A failure keeps the old root and shows the reason.
- The game restarts after a move (the engines hold open files); the F1 row says so before it starts.
- **[choice] after a verified move, delete the old copy?** Recommended: yes (the owner wants it "moved"), with the old path in the log.

## Android

Native code (both engines, fopen / mmap of the obb) needs real file paths, so the option decides where real paths can live.

| option | real paths | survives uninstall | permission | notes |
|---|---|---|---|---|
| (a) shared storage (e.g. `/sdcard/FFDimensions`, or an SD card) with **All files access** (`MANAGE_EXTERNAL_STORAGE`) + a folder picker | yes | **yes** | one switch in system Settings (special-access page, opened by the app) | fine for sideload; Play is out anyway. The picker's tree URI maps to a path (`primary:X` -> `/storage/emulated/0/X`, `ABCD-1234:X` -> `/storage/ABCD-1234/X`) |
| (b) `Android/data/<pkg>/files` (internal or SD card) | yes | **no** (deleted with the app) | none | adb reaches it (the save import uses it), but it does not fix the owner's uninstall case |
| (c) a SAF tree with copy-sync | no (copies) | yes | none | 420 MB of game files copied in and out, sync on every save, two copies to keep consistent: slow and fragile; not recommended |

**Recommendation: (a)**, opt-in. New installs keep the app-private default (no permission asked). "Move..." in F1 explains the permission,
opens the system page, then the picker. After an uninstall the permission and the pointer are gone (both are app state), so the first-start
screen gets **"Use an existing data folder"**: grant the permission, pick the folder, done, with no copy. That is exactly the owner's case
(debug -> release switch, or a reinstall): the saves and game files stay in the shared folder, and nothing needs adb.
**[choice] (a) as above** (recommended) / (b) only / both. **[choice] a suggested default for the picker**: `/sdcard/FFDimensions` (recommended).

## If the folder disappears (SD card removed, drive unmounted, folder deleted)

At start, if the pointer's folder is missing or not writable: a clear message ("The data folder <path> is not available (SD card or drive
removed?). Nothing was deleted."). **[choice]** Recommended: two buttons, **Use the default folder for this run** (the pointer stays, so the
folder is used again once it is back; the default root may have no game files and then shows the import screen; its saves are separate) and
**Quit**. Never auto-copy and never delete. Same rule if the folder vanishes during play: the save write fails as today (Error Code dialog);
no silent fallback mid-game.

## Interactions

- **Save import** (12-11): `import/` is inside the root, so it follows the move. Android keeps also checking `Android/data/<pkg>/files/import`
  (the adb route) whatever the root is.
- **Shared-save migration** (12-10) and the D8 `v120/` move: they run on the resolved root after the pointer, as today; a moved root has
  already been migrated, and an old-layout root picked with "Use existing" is migrated in place on first use.
- **Remove the other version** / **Import game files**: they act on the resolved root (no change).
- **1.1.3 window host** (`FFD_LAUNCHER`) and the Android 1.1.3 engine get the root from `datadir_open()`, so they follow the pointer.
- Tests: `FFD_DATA_DIR` keeps overriding everything, so the headless gates are unaffected.

## Build order (after the owner's choices)

1. M: pointer resolution + crash-safe move + "use existing" in `datadir.c` (shared), with an FFD_DATA_DIR-based test (move, crash at each
   step, missing folder). 2. M: Android permission + picker + first-start "Use an existing data folder", RP5 test on a test id, including an
   uninstall / reinstall that keeps the saves. 3. W: desktop F1 row + `SDL_ShowOpenFolderDialog`, Windows / Linux tests; M: the Mac.
