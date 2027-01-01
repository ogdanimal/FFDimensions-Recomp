# FFD 1.1.3 prototype (dynarmic A32): a separate CMake project, so the 1.2.0 build is untouched.
#   tools/v113/fetch-dynarmic.sh            (pinned dynarmic + Boost headers -> build/third_party)
#   cmake -S src/v113 -B build/v113 -G Ninja -DCMAKE_BUILD_TYPE=Release && ninja -C build/v113
# Output: build/v113/ffd113-proto (headless) and build/v113/ffd113-win (window). Uses the desktop deps of the main build (build/deps: Dawn, SDL3, fonts).
cmake_minimum_required(VERSION 3.20)
if(APPLE)
  set(CMAKE_OSX_DEPLOYMENT_TARGET 13.0 CACHE STRING "oldest macOS")
endif()
project(ffd113proto C CXX)
if(ANDROID OR (UNIX AND NOT APPLE))
  set(CMAKE_POSITION_INDEPENDENT_CODE ON)  # shared engines: libffd113spike.so (Android), libffd113.so (Linux) link v113core + dynarmic
endif()
get_filename_component(FFD_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(FFD_DEPS_DIR "${FFD_ROOT}/build/deps" CACHE PATH "Dawn, SDL3, fonts (tools/fetch-deps.sh)")
set(FFD_TP "${FFD_ROOT}/build/third_party")
# test-only environment hooks (src/runtime/testhooks.h, Fable 6.3): the root project's option when built from it (Windows, Android)
option(FFD_TEST_HOOKS "honour the test-only environment hooks (fault injection, test states, debug switches)" ON)
if(FFD_TEST_HOOKS)
  set(FFD_TEST_HOOKS_01 1)
else()
  set(FFD_TEST_HOOKS_01 0)
endif()
configure_file("${FFD_ROOT}/src/runtime/ffd_testhooks.h.in" "${CMAKE_CURRENT_BINARY_DIR}/config/ffd_testhooks.h")
include("${FFD_ROOT}/tools/pack/pack-source.cmake")
ffd_pack_source("${FFD_ROOT}" "${CMAKE_CURRENT_BINARY_DIR}/config")
include_directories("${CMAKE_CURRENT_BINARY_DIR}/config")  # every target here (v113core, v113host, ffd113)
if(NOT MSVC)  # no build-machine paths in released binaries (__FILE__, clang's lambda names), as in the root CMakeLists
  add_compile_options("-fmacro-prefix-map=${FFD_DEPS_DIR}/=deps/" "-fmacro-prefix-map=${FFD_ROOT}/=")
endif()
# Linux: every x86-64 processor, dynarmic too (it looks at the processor at run time), and no fused multiply-adds: the pixel art's colours (host/detmath.h)
# come out the same everywhere only without them. GitHub's gcc compiled for x86-64-v3 (tools/linux/check-cpu.sh)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
  add_compile_options(-march=x86-64 -mtune=generic)
endif()
if(NOT MSVC)
  add_compile_options($<$<COMPILE_LANGUAGE:C>:-ffp-contract=off>)
endif()
if(NOT EXISTS "${FFD_TP}/dynarmic/CMakeLists.txt")
  message(FATAL_ERROR "dynarmic missing: run tools/v113/fetch-dynarmic.sh")
endif()

set(CMAKE_C_STANDARD 11)
string(APPEND CMAKE_C_FLAGS " -fno-common")  # no tentative (common) globals: the engine object below hides every symbol but its entries
set(CMAKE_C_EXTENSIONS ON)
set(CMAKE_CXX_STANDARD 20)

# dynarmic: A32 frontend only, bundled externals, no tests
set(DYNARMIC_TESTS OFF CACHE BOOL "" FORCE)
set(DYNARMIC_FRONTENDS "A32" CACHE STRING "" FORCE)
set(DYNARMIC_USE_BUNDLED_EXTERNALS ON CACHE BOOL "" FORCE)
set(DYNARMIC_WARNINGS_AS_ERRORS OFF CACHE BOOL "" FORCE)
set(Boost_INCLUDE_DIR "${FFD_TP}/boost_1_86_0" CACHE PATH "" FORCE)
if(WIN32)
  add_compile_definitions(NOMINMAX)  # windows.h min/max macros break robin-map/xbyak; dynarmic sets /DNOMINMAX only for cl-style drivers
endif()
add_subdirectory("${FFD_TP}/dynarmic" dynarmic EXCLUDE_FROM_ALL)
# dynarmic and its externals always optimised: with no -O of their own, Debug-type builds (the Android debug APKs) compiled them -O0, and the
# JIT runtime then ran the RP5's 1.1.3 about 2x slower (render 19.3 -> 8.9 ms on the route; docs/V113-PROTO.md "Hitch causes", 12-10)
foreach(t dynarmic mcl fmt)
  if(TARGET ${t})
    # only where the build type sets no -O itself (Debug, or none): Release's -O3 / RelWithDebInfo's -O2 stay as they are
    target_compile_options(${t} PRIVATE $<$<NOT:$<CONFIG:Release,RelWithDebInfo,MinSizeRel>>:-O2>)
  endif()
endforeach()

if(ANDROID)
  # Android: a command-line ffd113-proto only (adb shell, no app), Dawn's Android prebuilt, no SDL library
  set(FFD_DEPS_DIR "${FFD_ROOT}/build/deps-android" CACHE PATH "" FORCE)
endif()
set(FFD_DAWN_LIB "${FFD_DEPS_DIR}/dawn/lib/libwebgpu_dawn.a")
set(FFD_SDL_LIB "${FFD_DEPS_DIR}/sdl3/lib/libSDL3.a")
set(SYSLIBS "${FFD_DAWN_LIB}" -ldl -lpthread -lm)
if(APPLE)
  list(APPEND SYSLIBS "-framework Metal" "-framework QuartzCore" "-framework IOSurface" "-framework IOKit"
       "-framework Foundation" "-framework CoreFoundation" "-framework CoreGraphics" "-framework Security")
  set(SDL_SYSLIBS "-framework Cocoa" "-framework AudioToolbox" "-framework CoreAudio" "-framework CoreVideo"
      "-framework CoreHaptics" "-framework GameController" "-framework ForceFeedback" "-framework Carbon"
      "-framework AVFoundation" "-framework CoreMedia" "-framework UniformTypeIdentifiers" -liconv)
endif()

set(SRC "${FFD_ROOT}/src")
# memory checks (docs/MEMORY-CHECKS.md, tools/memcheck): our code only, not dynarmic. With "address" mem.c poisons the guest's freed blocks
set(FFD_SANITIZE "" CACHE STRING "clang sanitizers for the engine (empty = none)")
if(FFD_SANITIZE)
  add_compile_options("-fsanitize=${FFD_SANITIZE}" -fsanitize-recover=all -fno-sanitize=alignment,function,vptr -fno-omit-frame-pointer)
  add_link_options("-fsanitize=${FFD_SANITIZE}")
  if(FFD_SANITIZE MATCHES "address")
    set_source_files_properties(mem.c PROPERTIES COMPILE_DEFINITIONS FFD_GUEST_ASAN=1 COMPILE_OPTIONS -fno-sanitize=address)
  endif()
endif()
# the guest runtime + shims + renderer, shared by the headless (ffd113-proto) and window (ffd113-win) hosts
add_library(v113core STATIC
  proto_game.c mapnow113.c proto_script.c pad113.c hooks113.c bgm113.c "${SRC}/runtime/bgmresume.c" enhance113.c floattest113.c fourjob113.c textfit113.c script113.c "${SRC}/runtime/saves.c" "${SRC}/runtime/textsafe.c" "${SRC}/runtime/savecheck.c" "${SRC}/runtime/sha256.c" mem.c loader.c cpu.cpp shims_libc.c shims_gl.c shims_sl.c jni32.c settings113.c cui_eng113.c interp113.c rewards113.c "${SRC}/runtime/interp_core.c" "${SRC}/runtime/interp_more.c"
  "${SRC}/runtime/freed.c" "${SRC}/runtime/artkeep.c" "${SRC}/runtime/sheetahead.c" "${SRC}/runtime/battlenext.c" "${SRC}/runtime/mapdata.c" "${SRC}/runtime/mapplace.c" "${SRC}/runtime/mapseen.c" "${SRC}/runtime/bestiary.c" "${SRC}/runtime/bstdata.c" "${SRC}/runtime/bstseen.c" "${SRC}/runtime/bstcount.c" "${SRC}/runtime/bstold.c" "${SRC}/runtime/obbfile.c" "${SRC}/runtime/jobart.c" "${SRC}/runtime/portraits.c" "${SRC}/runtime/dlgfaces.c" "${SRC}/runtime/padui.c" "${SRC}/runtime/anyjob.c" "${SRC}/runtime/jobpoints.c" "${SRC}/runtime/jobgifts.c" "${SRC}/runtime/jobwork.c" "${SRC}/runtime/placebtn.c" "${SRC}/runtime/cmdlay.c" "${SRC}/runtime/ctrlui.c" "${SRC}/runtime/ctrlui_hooks.c" "${SRC}/runtime/ctrlui_w.c" "${SRC}/runtime/abilpage.c" "${SRC}/runtime/equipask.c" "${SRC}/runtime/equippage.c" "${SRC}/runtime/statuspage.c" "${SRC}/runtime/magicpage.c" "${SRC}/host/settings.c" "${SRC}/runtime/keys.c" "${SRC}/runtime/ff.c" "${SRC}/runtime/rewards_core.c" "${SRC}/runtime/fourjob.c" "${SRC}/runtime/savelimit.c" "${SRC}/runtime/gamerules.c" "${SRC}/runtime/fjoptions.c" "${SRC}/runtime/overlay.c" "${SRC}/runtime/rando.c" "${SRC}/runtime/jobtext.c" "${SRC}/runtime/battle_speed.c" "${SRC}/gfx/gl1.cpp" "${SRC}/gfx/upscale.cpp" "${SRC}/gfx/xbr.cpp" "${SRC}/gfx/xbrz_glue.cpp" "${SRC}/third_party/xbrz/xbrz.cpp" "${SRC}/runtime/font.c" "${SRC}/runtime/textwrap.c" "${SRC}/runtime/langpack.c" "${SRC}/runtime/lang_es.c" "${SRC}/runtime/edgeload.c" "${SRC}/runtime/edgefill.c" "${SRC}/runtime/pixpack.c" "${SRC}/runtime/tilefill.c")
target_include_directories(v113core PUBLIC "${SRC}/runtime" "${FFD_ROOT}/build/gen"
  "${FFD_DEPS_DIR}/dawn/include" "${FFD_DEPS_DIR}/sdl3/include" "${FFD_DEPS_DIR}/sdl-src/include")
target_compile_options(v113core PRIVATE -O2 -g -Wall -Wno-unused-function $<$<COMPILE_LANGUAGE:C>:-ffp-contract=off>)
set_source_files_properties("${SRC}/runtime/keys.c" "${SRC}/runtime/padui.c" "${SRC}/runtime/anyjob.c" "${SRC}/runtime/jobwork.c" "${SRC}/runtime/cmdlay.c" "${SRC}/runtime/ctrlui_hooks.c" "${SRC}/runtime/ctrlui_w.c" "${SRC}/runtime/abilpage.c" "${SRC}/runtime/equipask.c" "${SRC}/runtime/equippage.c" "${SRC}/runtime/statuspage.c" "${SRC}/runtime/magicpage.c" "${SRC}/v113/cui_eng113.c" PROPERTIES COMPILE_DEFINITIONS FFD_V113)  # no 1.2.0 rt_pad_override
target_link_libraries(v113core PUBLIC dynarmic)
target_link_libraries(v113core PRIVATE merry::mcl)  # cpu.cpp uses the A32 IR emitter (hooks)
target_include_directories(v113core PRIVATE "${FFD_TP}/boost_1_86_0")
# the release's number, for a run's picture and its counts (runresult.c, datadir.c): the line of the root CMakeLists that every release changes
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${FFD_ROOT}/CMakeLists.txt")  # (macOS / Linux build this folder by itself: else it keeps the old number)
file(STRINGS "${FFD_ROOT}/CMakeLists.txt" FFD_APP_LINE REGEX "^ *set\\(FFD_RELEASE_VERSION \"[0-9.]+\"\\)" LIMIT_COUNT 1)
string(REGEX REPLACE "^[^\"]*\"([0-9.]+)\".*" "\\1" FFD_APP_VERSION "${FFD_APP_LINE}")
if(NOT FFD_APP_VERSION MATCHES "^[0-9.]+$")
  message(FATAL_ERROR "no line set(FFD_RELEASE_VERSION \"x.y.z\") in the root CMakeLists.txt: a run's picture and its since= need the version")
endif()
set_property(SOURCE "${SRC}/host/datadir.c" "${SRC}/host/runresult.c" APPEND PROPERTY COMPILE_DEFINITIONS "FFD_APP_VERSION=\"${FFD_APP_VERSION}\"")
# (as in the root CMakeLists.txt)
option(FFD_TAG_BUILD "this is the build of the release's tag" OFF)
set(FFD_FROM_TAG 0)
if(FFD_TAG_BUILD OR ("$ENV{GITHUB_REF_TYPE}" STREQUAL "tag" AND "$ENV{GITHUB_REF_NAME}" STREQUAL "v${FFD_APP_VERSION}"))
  set(FFD_FROM_TAG 1)
endif()
include("${FFD_ROOT}/tools/pack/news.cmake")
ffd_news("${FFD_ROOT}" "${CMAKE_CURRENT_BINARY_DIR}/config" "${FFD_APP_VERSION}" ${FFD_FROM_TAG})
set_property(SOURCE "${SRC}/host/update_ver.c" "${SRC}/host/update.c" APPEND PROPERTY COMPILE_DEFINITIONS "FFD_APP_VERSION=\"${FFD_APP_VERSION}\"" "FFD_FROM_TAG=${FFD_FROM_TAG}")
# the window host's shared 1.2.0 modules: F1 settings menu, its canvas, window options, data folder, GPU surface (src/host; SDL only, no engine)
set(V113HOST_SRC "${SRC}/host/settings_ui.c" "${SRC}/host/overlay.c" "${SRC}/host/bluepage.c" "${SRC}/host/styleart.c" "${SRC}/host/promptbar.c" "${SRC}/host/textbox.c" "${SRC}/host/namepage.c" "${SRC}/host/controls_page.c"
    "${SRC}/host/winopts.c" "${SRC}/host/hidewin.c" "${SRC}/host/remap.c" "${SRC}/host/settings_os.c" "${SRC}/host/datadir.c" "${SRC}/host/runfile.c" "${SRC}/host/par.c" "${SRC}/host/runcount.c" "${SRC}/host/runpic.c" "${SRC}/host/runresult.c" "${SRC}/host/shareout.c" "${SRC}/host/winlog.c" "${SRC}/host/rifts_title.c" "${SRC}/host/update_mac.c" "${SRC}/host/update_android.c" "${SRC}/host/runmark.c" "${SRC}/host/mapbtn.c" "${SRC}/host/reopen.c" "${SRC}/host/reopen_linux.c" "${SRC}/host/reopen_win.c" "${SRC}/host/reopen_mac.c" "${SRC}/host/reopen_android.c" "${SRC}/host/poslog.c" "${SRC}/host/hostfatal.c" "${SRC}/host/pix2010.c" "${SRC}/host/artstore.c" "${SRC}/host/custom_assets.c" "${SRC}/host/artsets.c" "${SRC}/host/artflow.c" "${SRC}/host/packsrc.c" "${SRC}/host/packdl.c" "${SRC}/host/packdl_job.c" "${SRC}/host/packkeep.c" "${SRC}/host/packnews.c" "${SRC}/host/updpages.c" "${SRC}/host/newspage.c" "${SRC}/host/jobpage.c" "${SRC}/host/newstext.c" "${SRC}/host/update.c" "${SRC}/host/update_job.c" "${SRC}/host/update_fake.c" "${SRC}/host/update_ver.c" "${SRC}/host/update_list.c" "${SRC}/host/update_name.c" "${SRC}/host/update_tar.c" "${SRC}/host/update_linux.c" "${SRC}/host/update_win.c" "${SRC}/host/update_zip.c" "${SRC}/host/update_sig.c" "${SRC}/third_party/monocypher/monocypher.c" "${SRC}/third_party/monocypher/monocypher-ed25519.c" "${SRC}/host/net_get.c" "${SRC}/host/net_fetch.c" "${SRC}/host/net_curl.c" "${SRC}/host/net_win.c" "${SRC}/host/net_android.c" "${SRC}/host/pixassets.c" "${SRC}/host/custom_android.c" "${SRC}/host/gameicon.c" "${SRC}/host/gpu_surface.c" "${SRC}/host/longpress.c" "${SRC}/host/touchq.c" "${SRC}/host/savedpics.c" "${SRC}/host/lookpic.c" "${SRC}/host/mappic.c" "${SRC}/host/mapsign.c" "${SRC}/host/mappage.c" "${SRC}/host/beastpage.c" "${SRC}/host/beastnote.c" "${SRC}/host/lookpage.c" "${SRC}/host/custpage.c" "${SRC}/host/menukit.c" "${SRC}/host/prelude.c" "${SRC}/host/menusound.c" "${SRC}/host/vorbis_impl.c")
if(WIN32)
  # All-in-one launcher on Windows x64 (docs/LAUNCHER.md section 6; added by the root CMakeLists from tools/win/build.bat): both 1.1.3 hosts
  # as ffd113.dll next to ffd.exe, loaded by launcher.c with LoadLibrary (the Android shape). Exports only the three entries
  # (engine-win.def); a DLL exports nothing else anyway, so the FFD_V113 copies of the shared runtime modules stay private. SDL is the
  # shared SDL3.dll and Dawn webgpu_dawn.dll: one copy of each per process, the same ones ffd.exe uses (root CMakeLists find_package).
  # The POSIX bits come from src/runtime/win32.c (its own copy in the DLL).
  target_sources(v113core PRIVATE "${SRC}/runtime/win32.c")
  target_link_libraries(v113core PUBLIC SDL3::Headers dawn::webgpu_dawn)
  target_compile_definitions(v113core PUBLIC _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_DEPRECATE)
  add_library(v113host STATIC ${V113HOST_SRC})
  target_include_directories(v113host PUBLIC "${SRC}/runtime" "${FFD_ROOT}/build/gen")
  target_compile_options(v113host PRIVATE -O2 -g -Wall -Wno-unused-function)
  target_link_libraries(v113host PUBLIC SDL3::Headers dawn::webgpu_dawn)
  target_compile_definitions(v113host PUBLIC _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_DEPRECATE)
  add_library(ffd113 SHARED engine_win.c engine_proto.c engine-win.def)
  target_compile_options(ffd113 PRIVATE -O2 -g -Wall)
  target_link_libraries(ffd113 PRIVATE v113host v113core SDL3::SDL3-shared dawn::webgpu_dawn ${FFD_CLANG_RT})
  set_target_properties(ffd113 PROPERTIES LINKER_LANGUAGE CXX)
  return()
endif()
if(ANDROID AND FFD_V113_IN_APP)
  # All-in-one Android app (docs/LAUNCHER.md section 6): the root CMakeLists of the app adds this directory. libffd113.so = the 1.1.3 window
  # host (main_win.c as ffd113_main) + the host modules + v113core + dynarmic. SDL is the app's libSDL3.so and Dawn is libmain.so's static copy
  # (libmain exports the wgpu* C API; DT_NEEDED libmain.so, already loaded when launcher.c dlopens this): one SDL and one Dawn in the process,
  # the Linux shape (12-10; the engine's own static Dawn was ~7 MB of the APK). Only ffd113_main and ffd113_set_import are exported.
  add_library(ffd113 SHARED engine_win.c ${V113HOST_SRC})
  target_include_directories(ffd113 PRIVATE "${SRC}/runtime" "${FFD_DEPS_DIR}/dawn/include" "${FFD_DEPS_DIR}/sdl-src/include")
  target_compile_options(ffd113 PRIVATE -O2 -g -Wall -Wno-unused-function)
  target_link_libraries(ffd113 PRIVATE v113core main SDL3::SDL3-shared log android dl m)  # main = libmain.so (root CMakeLists): Dawn
  target_link_options(ffd113 PRIVATE "-Wl,--exclude-libs,ALL" "-Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/engine.map" -Wl,-z,max-page-size=16384)
  set_target_properties(ffd113 PROPERTIES LINKER_LANGUAGE CXX)
  return()
endif()
if(ANDROID)
  add_executable(ffd113-proto main_proto.c sdl_stub_android.c)
  target_compile_options(ffd113-proto PRIVATE -O2 -g -Wall)
  target_link_libraries(ffd113-proto PRIVATE v113core "${FFD_DAWN_LIB}" log android dl m)
  set_target_properties(ffd113-proto PROPERTIES LINKER_LANGUAGE CXX)
  # debug-only JIT spike (docs/LAUNCHER.md section 6): the same headless host as a shared library for the cov test app (main -> ffd113_main,
  # only that symbol exported; main_sdl.c dlopens it with ENV FFD_V113_SPIKE=1). Copy it to build/v113-spike-libs/arm64-v8a to package it.
  add_library(ffd113spike SHARED main_proto.c sdl_stub_android.c)
  target_compile_definitions(ffd113spike PRIVATE main=ffd113_main)
  target_compile_options(ffd113spike PRIVATE -O2 -g -Wall)
  target_link_libraries(ffd113spike PRIVATE v113core "${FFD_DAWN_LIB}" log android dl m)
  target_link_options(ffd113spike PRIVATE "-Wl,--exclude-libs,ALL" "-Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/spike.map")
  set_target_properties(ffd113spike PROPERTIES LINKER_LANGUAGE CXX)
  return()
endif()
add_library(v113host STATIC ${V113HOST_SRC})
target_include_directories(v113host PUBLIC "${SRC}/runtime" "${FFD_ROOT}/build/gen"
  "${FFD_DEPS_DIR}/dawn/include" "${FFD_DEPS_DIR}/sdl3/include" "${FFD_DEPS_DIR}/sdl-src/include")
target_compile_options(v113host PRIVATE -O2 -g -Wall -Wno-unused-function)
foreach(t ffd113-proto ffd113-win)
  if(t STREQUAL "ffd113-proto")
    add_executable(${t} main_proto.c)
  else()
    add_executable(${t} main_win.c)
  endif()
  target_compile_options(${t} PRIVATE -O2 -g -Wall)
  if(t STREQUAL "ffd113-win")
    target_link_libraries(${t} PRIVATE v113host)
  endif()
  target_link_libraries(${t} PRIVATE v113core "${FFD_SDL_LIB}" ${SDL_SYSLIBS} ${SYSLIBS})
  set_target_properties(${t} PROPERTIES LINKER_LANGUAGE CXX)
endforeach()

if(APPLE)
  # All-in-one launcher (docs/LAUNCHER.md section 6, D7a): both 1.1.3 hosts as ONE relocatable object, build/v113-hook/ffd113engine.o, that
  # exports only ffd113_main (window host, main_win.c) and ffd113_proto_main (headless, main_proto.c). Every other symbol (the shared runtime
  # modules compiled with FFD_V113, dynarmic, fmt, mcl) becomes local, so the 1.2.0 build links it next to its own copies without a clash.
  # SDL, Dawn, libc and libc++ stay undefined and bind to the 1.2.0 executable's single copies. The 1.2.0 CMakeLists links it (FFD_V113_ENGINE).
  add_library(ffd113mains OBJECT engine_win.c engine_proto.c)  # main_win.c / main_proto.c with main renamed
  target_compile_options(ffd113mains PRIVATE -O2 -g -Wall)
  target_link_libraries(ffd113mains PRIVATE v113core v113host)  # include dirs
  set(ENG "${CMAKE_BINARY_DIR}/ffd113engine.o")
  add_custom_command(OUTPUT "${ENG}"
    COMMAND "${CMAKE_CXX_COMPILER}" -r -nostdlib -mmacosx-version-min=${CMAKE_OSX_DEPLOYMENT_TARGET} -o "${ENG}" $<TARGET_OBJECTS:ffd113mains> $<TARGET_FILE:v113host> $<TARGET_FILE:v113core>
            $<TARGET_FILE:dynarmic> $<TARGET_FILE:mcl> $<TARGET_FILE:fmt> -Wl,-exported_symbol,_ffd113_main -Wl,-exported_symbol,_ffd113_proto_main -Wl,-exported_symbol,_ffd113_set_import -Wl,-exported_symbol,_ffd113_set_saveio -Wl,-exported_symbol,_ffd113_set_runio
    # $<TARGET_OBJECTS>: an OBJECT library named in DEPENDS gives target order only, no file dependency (main_win.c / main_proto.c edits did not relink)
    DEPENDS ffd113mains $<TARGET_OBJECTS:ffd113mains> v113host v113core dynarmic mcl fmt COMMAND_EXPAND_LISTS VERBATIM)
  add_custom_target(ffd113engine ALL DEPENDS "${ENG}")
endif()

if(UNIX AND NOT APPLE)
  # All-in-one launcher on Linux (docs/LAUNCHER.md section 6): both 1.1.3 hosts as libffd113.so next to build/ffd, dlopened by launcher.c
  # (the Android shape; not the macOS -r object: ELF COMDAT merging, section 6). Exports only ffd113_main, ffd113_proto_main and
  # ffd113_set_import (engine-desktop.map); everything else, dynarmic and the FFD_V113 copies of the shared runtime modules included, is
  # local. SDL and Dawn stay undefined and bind to the single copies in ffd, which exports them (root CMakeLists.txt).
  add_library(ffd113 SHARED engine_win.c engine_proto.c)
  target_compile_options(ffd113 PRIVATE -O2 -g -Wall)
  target_link_libraries(ffd113 PRIVATE v113host v113core -ldl -lpthread -lm)
  target_link_options(ffd113 PRIVATE "-Wl,--exclude-libs,ALL" "-Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/engine-desktop.map")
  set_target_properties(ffd113 PROPERTIES LINKER_LANGUAGE CXX)
  # What ffd must provide (static SDL and Dawn only link the objects ffd itself uses): ffd113-imports.ld (EXTERN: pull them in) and
  # ffd113-imports.dyn (export them to the dynamic symbol table), both from the library's undefined SDL_* / wgpu* symbols.
  add_custom_command(TARGET ffd113 POST_BUILD
    COMMAND sh -c "nm -D --undefined-only \"$1\" | awk '$2 ~ /^(SDL_|wgpu)/ {print $2}' | sort -u > \"$2.syms\" && { echo 'EXTERN('; cat \"$2.syms\"; echo ')'; } > \"$2.ld\" && { echo '{'; sed 's/$/;/' \"$2.syms\"; echo '};'; } > \"$2.dyn\"" sh
            "$<TARGET_FILE:ffd113>" "${CMAKE_BINARY_DIR}/ffd113-imports"
    VERBATIM)
  if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
    # the same glibc 2.34 floor as ffd (src/runtime/glibc_compat.c; root CMakeLists FFD_GLIBC_COMPAT)
    target_sources(ffd113 PRIVATE "${SRC}/runtime/glibc_compat.c")
    target_compile_definitions(ffd113 PRIVATE FFD_GLIBC_COMPAT=1)
    target_link_options(ffd113 PRIVATE -static-libstdc++)
    foreach(_s sqrtf acosf asinf atan2f acoshf atanhf coshf sinhf log10f fmod fmodf hypotf __isoc23_strtol __isoc23_strtoll __isoc23_strtoul
               __isoc23_strtoull __isoc23_wcstol __isoc23_vsscanf __isoc23_sscanf __isoc23_fscanf strlcpy strlcat wcslcpy wcslcat arc4random)
      target_link_options(ffd113 PRIVATE "-Wl,--wrap=${_s}")
    endforeach()
  endif()
endif()
