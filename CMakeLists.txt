# The build for Windows x64, macOS (arm64) and Linux. The Makefile is a thin wrapper over this on Linux/macOS
# (`make` = configure into build/obj + build; the executables land in build/ffd and build/ffd-headless).
# Android "ref" flavour (-DFFD_REF=ON, Gradle productFlavor ref): the same app, but the ORIGINAL libjniproxy.so runs natively
#              instead of the generated C (reference for diffing; docs/REFERENCE.md). Links no generated code.
# Android:     Gradle drives this file (android/, docs/PLATFORM-ANDROID.md): libmain.so = ffdcore + the SDL window host.
# Windows: tools/win/build.bat (clang + Ninja, prebuilt generated C copied in; see docs/PLATFORM-WINDOWS.md).
#
#   Linux/macOS: tools/fetch-deps.sh once, then
#       cmake -S . -B build/obj && cmake --build build/obj -j       (or just `make -j`)
#   Windows:     cmake -S . -B <out> -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang \
#                      -DCMAKE_CXX_COMPILER=clang++ -DFFD_GEN_DIR=<build/gen> -DFFD_DEPS_DIR=<deps: dawn/, sdl3/, fonts/>
#
# The generated C (tools/recomp/ffdrecomp.py -> build/gen) is byte-identical on every host. On Linux/macOS this build
# runs the generator itself; on Windows (no Python/game files there) the build uses the copy made in WSL.
cmake_minimum_required(VERSION 3.24)

if(NOT WIN32 AND NOT CMAKE_TOOLCHAIN_FILE)  # (Android: the NDK toolchain file picks the compiler)
  # same toolchain as the old Makefile
  if(NOT CMAKE_C_COMPILER AND NOT DEFINED ENV{CC})
    set(CMAKE_C_COMPILER clang)
  endif()
  if(NOT CMAKE_CXX_COMPILER AND NOT DEFINED ENV{CXX})
    set(CMAKE_CXX_COMPILER clang++)
  endif()
endif()
if(APPLE)
  # Oldest macOS the build runs on (Dawn's prebuilt objects target 12.0; tools/fetch-deps.sh builds SDL3 with the
  # same target). Must be set before project().
  set(CMAKE_OSX_DEPLOYMENT_TARGET 13.0 CACHE STRING "oldest macOS")
endif()
project(FFDimensionsRecomp C CXX)

set(FFD_GEN_DIR "${CMAKE_SOURCE_DIR}/build/gen" CACHE PATH "generated C (ffdrecomp.py output)")
set(FFD_DEPS_DIR "${CMAKE_SOURCE_DIR}/build/deps" CACHE PATH "dependencies: dawn/, sdl3/ (installed), fonts/")
# No build-machine paths in released binaries (RC1 12-10: the Linux ffd carried /home/<user>/... from assert's __FILE__ in stb and
# webgpu_cpp.h and from clang's lambda names): __FILE__ and lambda names become relative. Debug info keeps full paths.
if(NOT MSVC)
  add_compile_options("-fmacro-prefix-map=${FFD_DEPS_DIR}/=deps/" "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")
endif()
# Linux: every x86-64 processor, whatever the compiler's own default is (Ubuntu's x86-64-v3 packages), and no fused multiply-adds in our C++
# either (tools/linux/check-cpu.sh)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
  add_compile_options(-march=x86-64 -mtune=generic -ffp-contract=off)
endif()
# Coverage build (docs/COVERAGE.md): the generator runs with FFD_COVERAGE=1 into build/gen-cov (counters per function and
# per branch-target block, cov.c table), and the runtime dumps them (src/runtime/cov.c). Default OFF: build/gen and the
# normal executables are untouched. Use a separate build dir (make cov: build/obj-cov, executables build/ffd*-cov).
option(FFD_COVERAGE "count function/block executions and dump them at exit (FFD_COV_OUT)" OFF)
# Fable review 6.3: test-only environment hooks (src/runtime/testhooks.h). Release packages build with OFF (tools/linux/package.sh,
# tools/win/package.sh, make dist, the Android release type); a generated header, so a switch rebuilds only the files that read them.
option(FFD_TEST_HOOKS "honour the test-only environment hooks (fault injection, test states, debug switches)" ON)
if(FFD_TEST_HOOKS)
  set(FFD_TEST_HOOKS_01 1)
else()
  set(FFD_TEST_HOOKS_01 0)
endif()
configure_file(src/runtime/ffd_testhooks.h.in "${CMAKE_BINARY_DIR}/config/ffd_testhooks.h")
include("${CMAKE_SOURCE_DIR}/tools/pack/pack-source.cmake")  # release/pack-source.txt: the pixel art download, off while that file is empty
ffd_pack_source("${CMAKE_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/config")
if(FFD_COVERAGE AND FFD_GEN_DIR STREQUAL "${CMAKE_SOURCE_DIR}/build/gen")
  set(FFD_GEN_DIR "${CMAKE_SOURCE_DIR}/build/gen-cov" CACHE PATH "" FORCE)
endif()
option(FFD_GENERATE "run the generator (Python venv + game lib in orig/) instead of using a prebuilt FFD_GEN_DIR" ON)
if(WIN32)
  set(FFD_GENERATE OFF CACHE BOOL "" FORCE)  # Windows compiles the C generated in WSL
endif()
if(ANDROID)
  set(FFD_GENERATE OFF CACHE BOOL "" FORCE)  # Android compiles the C generated on the Mac/Linux host (run `make` first)
  set(CMAKE_POSITION_INDEPENDENT_CODE ON)
endif()

# ---- generated C: funcs_NNN.c (count only known after a run), functable.c, funcs.h, import_hashes.h ----
# Design: if build/gen is missing, run the generator once at configure time so the file list can be globbed; the custom
# command below then lists those files as its OUTPUTs, so changing the generator or its inputs reruns it at build time
# (the glob uses CONFIGURE_DEPENDS: if the run changes the file count the next build reconfigures).
if(FFD_GENERATE)
  set(FFD_PYTHON "${CMAKE_SOURCE_DIR}/.venv/bin/python" CACHE FILEPATH "Python with capstone + pyelftools")
  if(NOT EXISTS "${FFD_PYTHON}")
    find_program(FFD_PYTHON_FALLBACK python3 REQUIRED)
    set(FFD_PYTHON "${FFD_PYTHON_FALLBACK}")
  endif()
  set(FFD_GEN_INPUTS "${CMAKE_SOURCE_DIR}/tools/recomp/ffdrecomp.py" "${CMAKE_SOURCE_DIR}/analysis/functions.tsv"
      "${CMAKE_SOURCE_DIR}/analysis/jumptables.txt" "${CMAKE_SOURCE_DIR}/orig/lib/arm64-v8a/libjniproxy.so")
  set(FFD_GEN_RUN ${CMAKE_COMMAND} "-DCOV=${FFD_COVERAGE}" "-DPY=${FFD_PYTHON}" "-DSRC=${CMAKE_SOURCE_DIR}" "-DOUT=${FFD_GEN_DIR}"
      -P "${CMAKE_SOURCE_DIR}/tools/run-generator.cmake")
  if(NOT EXISTS "${FFD_GEN_DIR}/funcs.h")
    message(STATUS "generating C into ${FFD_GEN_DIR}")
    execute_process(COMMAND ${FFD_GEN_RUN} RESULT_VARIABLE _rc)
    if(NOT _rc EQUAL 0)
      message(FATAL_ERROR "generator failed")
    endif()
  endif()
endif()
if(NOT EXISTS "${FFD_GEN_DIR}/funcs.h")
  message(FATAL_ERROR "no generated C in ${FFD_GEN_DIR}")
endif()
file(GLOB GEN_SRC CONFIGURE_DEPENDS "${FFD_GEN_DIR}/*.c")
option(FFD_REF "run the original libjniproxy.so natively instead of the generated C (Android arm64 only)" OFF)
if(FFD_REF)
  if(NOT ANDROID)
    message(FATAL_ERROR "FFD_REF needs Android arm64 (the original library is native arm64 code)")
  endif()
  set(GEN_SRC "")
  enable_language(ASM)
endif()
if(FFD_GENERATE)
  add_custom_command(OUTPUT "${FFD_GEN_DIR}/funcs.h" ${GEN_SRC}
    COMMAND ${FFD_GEN_RUN} DEPENDS ${FFD_GEN_INPUTS} "${CMAKE_SOURCE_DIR}/tools/run-generator.cmake"
    COMMENT "recompiling libjniproxy.so -> ${FFD_GEN_DIR}" VERBATIM)
  add_custom_command(OUTPUT "${FFD_GEN_DIR}/import_hashes.h"
    COMMAND "${CMAKE_SOURCE_DIR}/tools/mkhashes.sh" "${FFD_GEN_DIR}"
    DEPENDS "${CMAKE_SOURCE_DIR}/config/ffd-1.2.0.sha256" "${CMAKE_SOURCE_DIR}/config/ffd-1.2.0-extracted.sha256"
            "${CMAKE_SOURCE_DIR}/config/ffd-1.2.0-contents.txt"
            "${CMAKE_SOURCE_DIR}/config/ffd-1.1.3.sha256" "${CMAKE_SOURCE_DIR}/config/ffd-1.1.3-extracted.sha256"
            "${CMAKE_SOURCE_DIR}/config/ffd-1.1.3.sizes"
            "${CMAKE_SOURCE_DIR}/tools/mkhashes.sh"
    COMMENT "import_hashes.h" VERBATIM)  # (mkhashes.sh writes into FFD_GEN_DIR)
  add_custom_target(ffd_gen DEPENDS "${FFD_GEN_DIR}/funcs.h" "${FFD_GEN_DIR}/import_hashes.h")
elseif(ANDROID AND NOT FFD_REF AND NOT DEFINED ENV{CI})
  # Android compiles the C generated on the host: fail loudly when it is older than the generator inputs (ORCH 12-13: a cov APK
  # built from a stale build/gen-cov lacked new hooks). Runs every build (a configure-time check would not: Gradle keeps its configure).
  # CI decrypts its build/gen from the codegen job and is skipped; FFD_SKIP_GEN_CHECK=1 skips it too.
  add_custom_target(ffd_gen COMMAND ${CMAKE_COMMAND} "-DGEN=${FFD_GEN_DIR}" "-DSRC=${CMAKE_SOURCE_DIR}" "-DCOV=${FFD_COVERAGE}"
    -P "${CMAKE_SOURCE_DIR}/tools/check-gen-fresh.cmake" VERBATIM)
else()
  add_custom_target(ffd_gen)
endif()

# ---- dependencies ----
if(WIN32)
  # SDL3.dll (tools/win/build.bat -> deps/sdl3-dll): one SDL per process, shared by ffd.exe and ffd113.dll
  list(APPEND CMAKE_PREFIX_PATH "${FFD_DEPS_DIR}/dawn" "${FFD_DEPS_DIR}/sdl3-dll")
  find_package(Dawn REQUIRED CONFIG)
  set(SDL3_DIR "${FFD_DEPS_DIR}/sdl3-dll/cmake" CACHE PATH "" FORCE)  # not an older static install a cache remembers
  find_package(SDL3 REQUIRED CONFIG COMPONENTS SDL3-shared)
elseif(ANDROID)
  # Dawn prebuilt (Vulkan backend) + SDL3 built from source as libSDL3.so (tools/fetch-deps.sh android -> build/deps-android)
  set(FFD_DAWN_LIB "${FFD_DEPS_DIR}/dawn/lib/libwebgpu_dawn.a")
  if(NOT EXISTS "${FFD_DAWN_LIB}" OR NOT EXISTS "${FFD_DEPS_DIR}/sdl-src/CMakeLists.txt")
    message(FATAL_ERROR "Android deps missing in ${FFD_DEPS_DIR}: run tools/fetch-deps.sh android")
  endif()
  set(SDL_STATIC OFF CACHE BOOL "" FORCE)
  set(SDL_SHARED ON CACHE BOOL "" FORCE)
  set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
  set(SDL_TESTS OFF CACHE BOOL "" FORCE)
  set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
  add_subdirectory("${FFD_DEPS_DIR}/sdl-src" "${CMAKE_BINARY_DIR}/sdl3")
  set(FFD_SYSLIBS "${FFD_DAWN_LIB}" log android dl m z)  # z: import.c inflate_entry
else()
  # Same libraries and order as the old Makefile's link line (libs are plain files, no find_package).
  set(FFD_DAWN_LIB "${FFD_DEPS_DIR}/dawn/lib/libwebgpu_dawn.a")
  set(FFD_SDL_LIB "${FFD_DEPS_DIR}/sdl3/lib/libSDL3.a")
  foreach(_f "${FFD_DAWN_LIB}" "${FFD_SDL_LIB}")
    if(NOT EXISTS "${_f}")
      message(FATAL_ERROR "${_f} missing: run tools/fetch-deps.sh (Dawn prebuilt, SDL3 from source, fonts)")
    endif()
  endforeach()
  # after the SDL library on the link line
  set(FFD_SDL_SYSLIBS)
  # Dawn and the C library bits come last
  set(FFD_SYSLIBS "${FFD_DAWN_LIB}" -ldl -lpthread -lm)
  # Linux x86_64: run on glibc >= 2.34 (src/runtime/glibc_compat.c) without the build machine's libstdc++
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
    option(FFD_GLIBC_COMPAT "Linux: bind to glibc 2.34 symbol versions, static libstdc++ (portable binaries)" ON)
  endif()
  if(FFD_GLIBC_COMPAT)
    set(FFD_COMPAT_WRAP sqrtf acosf asinf atan2f acoshf atanhf coshf sinhf log10f fmod fmodf hypotf __isoc23_strtol
        __isoc23_strtoll __isoc23_strtoul __isoc23_strtoull __isoc23_wcstol __isoc23_vsscanf __isoc23_sscanf
        __isoc23_fscanf strlcpy strlcat wcslcpy wcslcat arc4random)
    # libgcc stays shared: its static unwinder needs glibc 2.35's _dl_find_object
    set(FFD_COMPAT_LINK -static-libstdc++)
    foreach(_s ${FFD_COMPAT_WRAP})
      list(APPEND FFD_COMPAT_LINK "-Wl,--wrap=${_s}")
    endforeach()
  endif()
  if(APPLE)
    # Dawn's Metal backend and SDL3's Cocoa/CoreAudio/GameController need frameworks
    list(APPEND FFD_SYSLIBS "-framework Metal" "-framework QuartzCore" "-framework IOSurface" "-framework IOKit"
         "-framework Foundation" "-framework CoreFoundation" "-framework CoreGraphics" "-framework Security")
    set(FFD_SDL_SYSLIBS "-framework Cocoa" "-framework AudioToolbox" "-framework CoreAudio" "-framework CoreVideo"
        "-framework CoreHaptics" "-framework GameController" "-framework ForceFeedback" "-framework Carbon"
        "-framework AVFoundation" "-framework CoreMedia" "-framework UniformTypeIdentifiers" -liconv)
  endif()
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_EXTENSIONS ON)  # gnu11
set(CMAKE_CXX_STANDARD 20)
if(NOT WIN32 AND NOT ANDROID)
  set(CMAKE_CXX_EXTENSIONS OFF)  # -std=c++20, as the Makefile
  # executables go to build/ (build/ffd, build/ffd-headless: the test scripts and package-macos.sh use these paths)
  set(FFD_BIN_DIR "${CMAKE_SOURCE_DIR}/build" CACHE PATH "where ffd and ffd-headless go")  # (tools/memcheck: a folder of its own)
  set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${FFD_BIN_DIR}")
endif()
# memory checks (docs/MEMORY-CHECKS.md, tools/memcheck): e.g. -DFFD_SANITIZE=address,undefined. Our code and the generated C; Dawn and SDL
# are prebuilt, so there only what they pass to the C library is seen
set(FFD_SANITIZE "" CACHE STRING "clang sanitizers for ffd (empty = none)")
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")  # static CRT: no VC++ redistributable needed

file(GLOB RT_SRC CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/runtime/*.c")
file(GLOB GFX_SRC CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/gfx/*.cpp")
list(APPEND GFX_SRC "${CMAKE_SOURCE_DIR}/src/third_party/xbrz/xbrz.cpp")  # Zenju xBRZ 1.8, GPL-3.0 (owner 12-12; src/third_party/xbrz/PIN.txt)
# every src/host/*.c except the two entry points (static lib: only the members a host references are linked)
file(GLOB HOST_SRC CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/host/*.c")
list(FILTER HOST_SRC EXCLUDE REGEX "/main_[a-z]+\\.c$")
list(APPEND HOST_SRC "${CMAKE_SOURCE_DIR}/src/third_party/monocypher/monocypher.c" "${CMAKE_SOURCE_DIR}/src/third_party/monocypher/monocypher-ed25519.c")  # Monocypher 4.0.2: the update's signature (its PIN.txt)
# the release's number, for a run's picture and its counts (runresult.c, datadir.c): the line of the root CMakeLists that every release changes
file(STRINGS "${CMAKE_SOURCE_DIR}/CMakeLists.txt" FFD_APP_LINE REGEX "^ *set\\(FFD_RELEASE_VERSION \"[0-9.]+\"\\)" LIMIT_COUNT 1)
string(REGEX REPLACE "^[^\"]*\"([0-9.]+)\".*" "\\1" FFD_APP_VERSION "${FFD_APP_LINE}")
if(NOT FFD_APP_VERSION MATCHES "^[0-9.]+$")
  message(FATAL_ERROR "no line set(FFD_RELEASE_VERSION \"x.y.z\") in the root CMakeLists.txt: a run's picture and its since= need the version")
endif()
set_property(SOURCE "${CMAKE_SOURCE_DIR}/src/host/datadir.c" "${CMAKE_SOURCE_DIR}/src/host/runresult.c" APPEND PROPERTY COMPILE_DEFINITIONS "FFD_APP_VERSION=\"${FFD_APP_VERSION}\"")
# the update from inside the game looks for new versions only in the build of the release's own tag (GitHub's release workflow); every other build is
# "an own build" and never looks. A rehearsal on this PC: cmake -DFFD_TAG_BUILD=ON
option(FFD_TAG_BUILD "this is the build of the release's tag" OFF)
set(FFD_FROM_TAG 0)
if(FFD_TAG_BUILD OR ("$ENV{GITHUB_REF_TYPE}" STREQUAL "tag" AND "$ENV{GITHUB_REF_NAME}" STREQUAL "v${FFD_APP_VERSION}"))
  set(FFD_FROM_TAG 1)
endif()
include("${CMAKE_SOURCE_DIR}/tools/pack/news.cmake")
ffd_news("${CMAKE_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/config" "${FFD_APP_VERSION}" ${FFD_FROM_TAG})  # "What's new in this version"
set_property(SOURCE "${CMAKE_SOURCE_DIR}/src/host/update_ver.c" "${CMAKE_SOURCE_DIR}/src/host/update.c" APPEND PROPERTY COMPILE_DEFINITIONS "FFD_APP_VERSION=\"${FFD_APP_VERSION}\"" "FFD_FROM_TAG=${FFD_FROM_TAG}")
if(APPLE)  # the native file-or-folder panel (datadir_pick_file); Cocoa is linked for SDL already
  enable_language(OBJC)
  list(APPEND HOST_SRC "${CMAKE_SOURCE_DIR}/src/host/mac_pick.m" "${CMAKE_SOURCE_DIR}/src/host/net_mac.m" "${CMAKE_SOURCE_DIR}/src/host/shareout_mac.m")  # net_mac.m: the pixel art download; shareout_mac.m: a run's picture
  set_source_files_properties("${CMAKE_SOURCE_DIR}/src/host/net_mac.m" PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
endif()

# -ffp-contract=off: the host compiler must not fuse a guest fmul + fadd into an FMA (different rounding).
set(FFD_C_FLAGS -O2 -ffp-contract=off -Wall -Wno-unused-label -Wno-unused-variable -Wno-constant-conversion
    -Wno-unused-function)
set(FFD_CXX_FLAGS -O2 -Wall)
if(NOT WIN32 AND NOT ANDROID)
  list(APPEND FFD_C_FLAGS -g)
  list(APPEND FFD_CXX_FLAGS -g)
endif()
set(FFD_REF_SRC)
if(FFD_REF)
  set(FFD_REF_SRC "${CMAKE_SOURCE_DIR}/src/runtime/ref_native.S")
endif()
add_library(ffdcore STATIC ${GEN_SRC} ${RT_SRC} ${GFX_SRC} ${HOST_SRC} ${FFD_REF_SRC})
if(FFD_REF)
  target_compile_definitions(ffdcore PUBLIC FFD_REF=1)
endif()
add_dependencies(ffdcore ffd_gen)
if(FFD_GLIBC_COMPAT)
  target_compile_definitions(ffdcore PRIVATE FFD_GLIBC_COMPAT=1)
endif()
target_include_directories(ffdcore PUBLIC src/runtime "${FFD_GEN_DIR}" "${CMAKE_BINARY_DIR}/config")
if(FFD_COVERAGE)
  target_compile_definitions(ffdcore PUBLIC FFD_COVERAGE=1)
endif()
target_compile_options(ffdcore PRIVATE $<$<COMPILE_LANGUAGE:C>:${FFD_C_FLAGS}> $<$<COMPILE_LANGUAGE:CXX>:${FFD_CXX_FLAGS}>)
# The generated C is game-derived: no warning, and no source line under any diagnostic, so a build log (CI logs become public)
# can never quote it (Fable CI review C.5). Source options come after the target's, so -w wins over -Wall. Errors still fail the build.
if(GEN_SRC)
  set_source_files_properties(${GEN_SRC} PROPERTIES COMPILE_OPTIONS "-w;-fno-caret-diagnostics")
endif()
if(FFD_SANITIZE)  # the generated C without UBSan: its shifts, overflows and unaligned words are the guest CPU's, on purpose
  set(FFD_SAN_FLAGS "-fsanitize=${FFD_SANITIZE}" -fsanitize-recover=all -fno-sanitize=alignment,function,vptr -fno-omit-frame-pointer)
  target_compile_options(ffdcore PUBLIC ${FFD_SAN_FLAGS})
  target_link_options(ffdcore PUBLIC "-fsanitize=${FFD_SANITIZE}")
  if(GEN_SRC)
    set_source_files_properties(${GEN_SRC} PROPERTIES COMPILE_OPTIONS "-w;-fno-caret-diagnostics;-fno-sanitize=undefined")
  endif()
endif()

if(WIN32)
  target_link_libraries(ffdcore PUBLIC dawn::webgpu_dawn)
  # src/host/textbox.c and import.c (now in ffdcore) include SDL: headers only, the SDL library goes to ffd
  target_link_libraries(ffdcore PRIVATE SDL3::Headers)
  target_compile_definitions(ffdcore PUBLIC _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_DEPRECATE)
  # _Float16 and __int128 helpers (__truncsfhf2, __extendhfsf2, __multi3 ...) live in compiler-rt's builtins
  execute_process(COMMAND "${CMAKE_C_COMPILER}" --print-libgcc-file-name --rtlib=compiler-rt
                  OUTPUT_VARIABLE FFD_CLANG_RT OUTPUT_STRIP_TRAILING_WHITESPACE)
  target_link_libraries(ffdcore PUBLIC "${FFD_CLANG_RT}")
elseif(ANDROID)
  target_include_directories(ffdcore PUBLIC "${FFD_DEPS_DIR}/dawn/include" "${FFD_DEPS_DIR}/sdl-src/include")
  target_link_libraries(ffdcore PUBLIC log)
else()
  target_include_directories(ffdcore PUBLIC "${FFD_DEPS_DIR}/dawn/include" "${FFD_DEPS_DIR}/sdl3/include")
endif()

foreach(t mapsave-test mapseen-test)  # test programs, only when asked for by name: cmake --build DIR --target mapsave-test (Linux, macOS: tools/ci/host-checks.sh)
  if(EXISTS "${CMAKE_SOURCE_DIR}/tools/win/${t}.c")
    add_executable(${t} EXCLUDE_FROM_ALL tools/win/${t}.c $<$<BOOL:${WIN32}>:${CMAKE_SOURCE_DIR}/src/runtime/win32.c>)
    if(WIN32)
      target_compile_definitions(${t} PRIVATE _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_DEPRECATE)
    endif()
  endif()
endforeach()

if(ANDROID)
  # libmain.so: SDLActivity loads libSDL3.so then libmain.so and calls its SDL_main (main_sdl.c). No executables here.
  add_library(main SHARED src/host/main_sdl.c src/host/touch_android.c)  # touch_android.c: the on-screen gamepad's JNI (v0.1.2)
  target_compile_options(main PRIVATE ${FFD_C_FLAGS})
  target_link_libraries(main PRIVATE ffdcore SDL3::SDL3-shared ${FFD_SYSLIBS})
  set_target_properties(main PROPERTIES LINKER_LANGUAGE CXX)
  target_link_options(main PRIVATE -Wl,-z,max-page-size=16384)  # 16 KB pages (Android 15+)
  # All-in-one launcher (docs/LAUNCHER.md section 6): the 1.1.3 engine as libffd113.so next to libmain.so (src/v113, FFD_V113_IN_APP),
  # loaded by launcher.c with dlopen when 1.1.3 is played. Needs dynarmic (tools/v113/fetch-dynarmic.sh); FFD_NO_V113=ON builds without it.
  option(FFD_NO_V113 "Android: build the app without the 1.1.3 engine" OFF)
  if(NOT FFD_NO_V113 AND EXISTS "${CMAKE_SOURCE_DIR}/build/third_party/dynarmic/CMakeLists.txt")
    set(FFD_V113_IN_APP ON)
    add_subdirectory(src/v113 "${CMAKE_BINARY_DIR}/v113")  # libffd113.so links libmain.so (its Dawn), so it builds after it
    target_compile_definitions(main PRIVATE FFD_WITH_V113=1)
    set_source_files_properties("${CMAKE_SOURCE_DIR}/src/host/launcher.c" "${CMAKE_SOURCE_DIR}/src/host/import.c" PROPERTIES COMPILE_DEFINITIONS FFD_WITH_V113=1)
  endif()
  return()
endif()

add_executable(ffd-headless src/host/main_headless.c)
add_executable(ffd src/host/main_sdl.c)
# All-in-one launcher (docs/LAUNCHER.md section 6, D7a): the 1.1.3 engine object from the src/v113 project (one relocatable .o, only
# ffd113_main / ffd113_proto_main global; `make` builds it first into build/v113-hook). macOS only for now; OFF = a 1.2.0-only ffd.
if((APPLE OR WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "Linux") AND EXISTS "${CMAKE_SOURCE_DIR}/build/third_party/dynarmic/CMakeLists.txt" AND NOT FFD_COVERAGE)
  set(FFD_V113_DEFAULT ON)
else()
  set(FFD_V113_DEFAULT OFF)
endif()
option(FFD_WITH_V113 "link the 1.1.3 engine into ffd" ${FFD_V113_DEFAULT})
set(FFD_V113_ENGINE "${CMAKE_SOURCE_DIR}/build/v113-hook/ffd113engine.o" CACHE FILEPATH "the 1.1.3 engine object (src/v113 target ffd113engine)")
if(FFD_WITH_V113 AND WIN32)
  # Windows (docs/LAUNCHER.md section 6): the engine is ffd113.dll from the src/v113 project built here (tools/win/build.sh copies
  # build/third_party next to the sources), next to ffd.exe and loaded by launcher.c with LoadLibrary.
  add_subdirectory(src/v113 "${CMAKE_BINARY_DIR}/v113")
  add_dependencies(ffd ffd113)
  target_compile_definitions(ffd PRIVATE FFD_WITH_V113=1)
  # built straight next to ffd.exe (a post-build copy on ffd would miss engine-only rebuilds)
  set_target_properties(ffd113 PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
  set_source_files_properties("${CMAKE_SOURCE_DIR}/src/host/launcher.c" "${CMAKE_SOURCE_DIR}/src/host/import.c" PROPERTIES COMPILE_DEFINITIONS FFD_WITH_V113=1)
elseif(FFD_WITH_V113 AND NOT APPLE)
  # Linux (docs/LAUNCHER.md section 6): the engine is build/v113-hook/libffd113.so, copied next to ffd and dlopened by launcher.c. ffd
  # links in and exports the SDL / Dawn symbols the library leaves undefined (lists written by its POST_BUILD step).
  set(FFD_V113_DIR "${CMAKE_SOURCE_DIR}/build/v113-hook" CACHE PATH "the build folder of src/v113 (libffd113.so)")
  target_compile_definitions(ffd PRIVATE FFD_WITH_V113=1)
  target_link_options(ffd PRIVATE "-Wl,--dynamic-list=${FFD_V113_DIR}/ffd113-imports.dyn" "${FFD_V113_DIR}/ffd113-imports.ld")
  set_property(TARGET ffd APPEND PROPERTY LINK_DEPENDS "${FFD_V113_DIR}/ffd113-imports.ld" "${FFD_V113_DIR}/libffd113.so")
  add_custom_command(TARGET ffd POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different "${FFD_V113_DIR}/libffd113.so" "$<TARGET_FILE_DIR:ffd>/libffd113.so")
  set_source_files_properties("${CMAKE_SOURCE_DIR}/src/host/launcher.c" "${CMAKE_SOURCE_DIR}/src/host/import.c" PROPERTIES COMPILE_DEFINITIONS FFD_WITH_V113=1)
elseif(FFD_WITH_V113)
  set_source_files_properties("${FFD_V113_ENGINE}" PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)
  target_sources(ffd PRIVATE "${FFD_V113_ENGINE}")
  target_compile_definitions(ffd PRIVATE FFD_WITH_V113=1)
  set_source_files_properties("${CMAKE_SOURCE_DIR}/src/host/launcher.c" "${CMAKE_SOURCE_DIR}/src/host/import.c" PROPERTIES COMPILE_DEFINITIONS FFD_WITH_V113=1)
endif()
if(WIN32)
  target_link_libraries(ffd-headless PRIVATE ffdcore)
  target_link_libraries(ffd PRIVATE ffdcore SDL3::SDL3-shared)
else()
  # link order as the Makefile: objects, SDL, SDL system libs, Dawn + libc bits + frameworks (C++ driver: Dawn/gl1)
  target_link_libraries(ffd-headless PRIVATE ffdcore ${FFD_SYSLIBS})
  target_link_libraries(ffd PRIVATE ffdcore "${FFD_SDL_LIB}" ${FFD_SDL_SYSLIBS} ${FFD_SYSLIBS})
  if(FFD_GLIBC_COMPAT)
    target_link_options(ffd PRIVATE ${FFD_COMPAT_LINK})
    target_link_options(ffd-headless PRIVATE ${FFD_COMPAT_LINK})
  endif()
  set_target_properties(ffd ffd-headless PROPERTIES LINKER_LANGUAGE CXX)
endif()
foreach(t ffd ffd-headless)
  if(FFD_COVERAGE)
    set_target_properties(${t} PROPERTIES OUTPUT_NAME ${t}-cov)  # build/ffd-cov, build/ffd-headless-cov
  endif()
  target_compile_options(${t} PRIVATE ${FFD_C_FLAGS})
  if(WIN32)
    # generated code nests one host call per guest call: give the main thread the stack Linux has (and more)
    target_link_options(${t} PRIVATE -Wl,/STACK:16777216)
    if(t STREQUAL "ffd")  # a GUI program: no console window (stderr still goes wherever the parent redirects it)
      target_link_options(${t} PRIVATE -Wl,/SUBSYSTEM:WINDOWS -Wl,/ENTRY:mainCRTStartup)
    endif()
    add_custom_command(TARGET ${t} POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different "${FFD_DEPS_DIR}/dawn/bin/webgpu_dawn.dll"
              "${FFD_DEPS_DIR}/dawn/bin/dxcompiler.dll" "${FFD_DEPS_DIR}/dawn/bin/dxil.dll" "$<TARGET_FILE:SDL3::SDL3-shared>"
              "$<TARGET_FILE_DIR:${t}>")
  endif()
endforeach()
if(WIN32)
  # fonts next to the executables (font.c looks in <exe dir>/deps/fonts); on Linux/macOS build/ffd finds build/deps/fonts
  file(COPY "${FFD_DEPS_DIR}/fonts" DESTINATION "${CMAKE_BINARY_DIR}/deps")
  # icon + version resource: tools/win/build.sh puts ffd.ico and version.txt (git describe) next to build/gen
  set(FFD_WIN_RES "${FFD_GEN_DIR}/../win")
  if(EXISTS "${FFD_WIN_RES}/ffd.ico")
    enable_language(RC)
    set(FFD_VERSION "dev")
    if(EXISTS "${FFD_WIN_RES}/version.txt")
      file(STRINGS "${FFD_WIN_RES}/version.txt" FFD_VERSION LIMIT_COUNT 1)
    endif()
    set(FFD_RELEASE_VERSION "0.9.7.5")  # owner 12-11: the first public release was 0.1.0; 0.1.1 = 12-13 fixes; 0.1.2 = 12-13 features; 0.1.3 = 12-13 hotfix; 0.1.4 = 12-14 controller look; 0.5.0 = 12-15 frame rates, pacing, look hold; 0.5.1 = 12-16 walk-in / smoothing fix, launcher follow-ups, review nits; 0.6.0 = pixel mode; 0.6.1 = Pixel-perfect input fixes, issue #14; 0.7.0 = one pixel assets import, custom art, menu styles, Coins / slot fixes; 0.7.5 = the new settings menu (touch + controller layouts), menu portraits, Colours for your art; 0.7.6 = hotfix: 1.1.3 exit crash, import one folder deeper, women's job sprites (#19), Pixel art order; 0.8.0 = pixel art download, several art sets, whole maps in pixel art; 0.8.1 = hotfix: the party jumped at a first turn, Linux on older processors; 0.9.0 = Dimensional Rifts, the menus (Android versionName / macOS bundle use the same number)
    # the Windows resource wants four numbers: x.y.z gets a 0, x.y.z.w (a quick fix release, the first: 0.9.2.1) is four already
    string(REPLACE "." "," FFD_VER_NUM "${FFD_RELEASE_VERSION}")
    if(NOT FFD_RELEASE_VERSION MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+\\.[0-9]+$")
      string(APPEND FFD_VER_NUM ",0")
    endif()
    set_property(SOURCE "${CMAKE_SOURCE_DIR}/src/host/winlog.c" APPEND PROPERTY COMPILE_DEFINITIONS  # the log file's first line (owner 12-21)
                 "FFD_LOG_RELEASE=\"${FFD_RELEASE_VERSION}\"" "FFD_LOG_BUILD=\"${FFD_VERSION}\"")
    configure_file("${FFD_WIN_RES}/ffd.ico" "${CMAKE_BINARY_DIR}/res/ffd.ico" COPYONLY)
    configure_file("${CMAKE_SOURCE_DIR}/tools/win/ffd.rc.in" "${CMAKE_BINARY_DIR}/res/ffd.rc" @ONLY)
    target_sources(ffd PRIVATE "${CMAKE_BINARY_DIR}/res/ffd.rc")
  endif()
  # UTF-8 code page for the whole process (paths with non-ASCII letters): a .manifest source is merged by the linker into the one it embeds
  if(TARGET ffd)
    # the DLLs come from a folder per version, ffd-<version>, named in that manifest (12-29: the update from inside the game changes ffd.exe alone,
    # in one step). They lie beside the programs as well, for ffd-headless.exe; ffd.exe never takes those
    if(NOT FFD_RELEASE_VERSION)
      set(FFD_RELEASE_VERSION "dev")
    endif()
    set(FFD_WIN_PARTS "ffd-${FFD_RELEASE_VERSION}")
    configure_file("${CMAKE_SOURCE_DIR}/tools/win/ffd.exe.manifest" "${CMAKE_BINARY_DIR}/res/ffd.exe.manifest" @ONLY)
    configure_file("${CMAKE_SOURCE_DIR}/tools/win/version-folder.manifest" "${CMAKE_BINARY_DIR}/${FFD_WIN_PARTS}/${FFD_WIN_PARTS}.manifest" @ONLY)
    target_sources(ffd PRIVATE "${CMAKE_BINARY_DIR}/res/ffd.exe.manifest")
    set(FFD_WIN_PARTS_ENGINE)
    if(TARGET ffd113)
      set(FFD_WIN_PARTS_ENGINE "$<TARGET_FILE:ffd113>")
    endif()
    add_custom_target(ffd-parts ALL COMMAND ${CMAKE_COMMAND} -E copy_if_different "${FFD_DEPS_DIR}/dawn/bin/webgpu_dawn.dll"
                      "${FFD_DEPS_DIR}/dawn/bin/dxcompiler.dll" "${FFD_DEPS_DIR}/dawn/bin/dxil.dll" "$<TARGET_FILE:SDL3::SDL3-shared>" ${FFD_WIN_PARTS_ENGINE}
                      "${CMAKE_BINARY_DIR}/${FFD_WIN_PARTS}")
    add_dependencies(ffd-parts ffd)
    if(TARGET ffd113)
      add_dependencies(ffd-parts ffd113)
    endif()
  endif()
endif()

if(APPLE)
  # build/FFDimensions.app (ad-hoc signed) and build/dist/*.zip + .dmg
  add_custom_target(app COMMAND "${CMAKE_SOURCE_DIR}/tools/package-macos.sh" DEPENDS ffd ffd-headless
                    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}" USES_TERMINAL)
  add_custom_target(dist COMMAND "${CMAKE_SOURCE_DIR}/tools/package-macos.sh" dist DEPENDS ffd ffd-headless
                    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}" USES_TERMINAL)
endif()
