# Linux (x86_64) release package

Building and running from source: README "Build and run (Linux)". This file is about the release tarball.

## Package

```bash
tools/linux/package.sh        # runs make first; -> build/dist/FFDimensions-linux-x64-<git describe>.tar.gz
```
One folder `FFDimensions-linux-x64-<version>/` with `ffd` (stripped), `deps/fonts/` (Noto; font.c looks in
`<exe dir>/deps/fonts`), `README.txt` (what it is, the five Play 1.2.0 splits, first run, `~/.local/share/FFDimensions/`,
reset, settings, controls), `THIRD-PARTY.txt`, `ffdimensions.desktop`, `ffdimensions.png` (256 px placeholder from
`tools/mkicon.c`, no game art) and `install-desktop-entry.sh` (writes `~/.local/share/applications/ffdimensions.desktop`
with this folder's absolute paths, and the icon into `~/.local/share/icons/hicolor/256x256/apps/`). Sources:
`tools/linux/`. The script fails if the tarball holds anything else (no `.so`, `.obb`, `.apk`, game data, `raw/`,
saves) or if `ffd` needs a glibc symbol newer than 2.34. A package made from uncommitted changes is named `...-dirty`.
No AppImage: it would need appimagetool, which is not installed; the tarball runs from any folder.

`ffd` links SDL3 and Dawn statically and needs only `libc`, `libm`, `libgcc_s` and, at run time, X11 or Wayland
libraries and a Vulkan driver (`libvulkan.so.1`), which SDL and Dawn open with dlopen.

## Portable binary: glibc 2.34+ (CMake `FFD_GLIBC_COMPAT`, on for Linux x86_64)

Built on Ubuntu 26.04 (glibc 2.43), a plain link needs glibc 2.43: glibc gave new symbol versions to the C23
`strtol`/`sscanf` family, `strlcpy`/`strlcat`, `fmod`/`fmodf` (2.38), `hypotf` (2.35), `arc4random` (2.36) and `sqrtf`, `acosf`, `asinf`,
`atan2f`, `acoshf`, `atanhf`, `coshf`, `sinhf`, `log10f` (2.43), and every object (ours, SDL3, the prebuilt Dawn)
binds to the newest. `FFD_GLIBC_COMPAT` links with `-Wl,--wrap=<name>` for each, and `src/runtime/glibc_compat.c`
defines the `__wrap_<name>` functions, which call the `GLIBC_2.2.5` versions (same results: the newer versions only
drop the old SVID error handling or add C23 `0b` prefixes), or implement `strlcpy` & co. and `arc4random` (getrandom)
directly. libstdc++ is linked statically (`-static-libstdc++`; GCC runtime library exception); libgcc stays shared
because its static unwinder calls glibc 2.35's `_dl_find_object`. Result: `GLIBC_2.34` at most (pthread and dl
symbols moved into libc in 2.34), i.e. Ubuntu 22.04, Debian 12, Fedora 35, RHEL 9 and later.

If a new dependency brings another versioned symbol, `package.sh` stops and lists it: add the name to
`FFD_COMPAT_WRAP` in CMakeLists.txt and a wrapper in glibc_compat.c. The wrappers live in one object of the ffdcore
archive, pulled in by our own references (generated code calls `sqrtf`), so SDL's and Dawn's references, which come
later on the link line, resolve to it as well.

## Checked 12-07 (worker A gen 9)

- `tools/linux/package.sh` → `build/dist/FFDimensions-linux-x64-feb359c.tar.gz` (27 MB, 11 files, "no game files",
  "ffd needs GLIBC_2.34"); unpacked and run again from there (import + title).
- Unpacked into a fresh folder, `./ffd` in app mode with `FFD_DATA_DIR=<new folder>` and
  `FFD_IMPORT_DIR=<your game files>/ffd-1.2.0`: import of the five splits, title (fonts from the package's
  `deps/fonts`), F1 settings menu; `settings.ini` written next to `config.txt`, `game/`, `ffd-data/` (since 12-10 under `v120/`, docs/LAUNCHER.md section 3). A second run with
  `language=ko` in that file started in Korean.
- Ubuntu 22.04 container (podman, glibc 2.35): the packaged `ffd` loads and parses its arguments; `ffd-headless`
  (same link options) renders the title with Mesa's llvmpipe Vulkan installed in the container.
- Not checked: a real Linux desktop (Wayland session, GPU driver, the portal folder dialog), the .desktop entry in a
  real menu.
