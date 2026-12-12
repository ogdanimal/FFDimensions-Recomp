@echo off
rem Windows x64 build (docs/PLATFORM-WINDOWS.md): clang from the LLVM release (MSVC target) + the VS Build Tools'
rem libraries, CMake and Ninja. Run from WSL by tools/win/build.sh, or from any cmd:
rem   tools\win\build.bat <source dir> <deps dir> <output dir>
rem deps: dawn\ (encounter/dawn windows-amd64 prebuilt), sdl-src\ (SDL3 source, built and installed to sdl3-dll\ here),
rem fonts\. The source dir holds build\gen (generated C, made in WSL; byte-identical on every host).
setlocal
set "SRC=%~1"
set "DEPS=%~2"
set "OUT=%~3"
if "%OUT%"=="" (echo usage: build.bat ^<source dir^> ^<deps dir^> ^<output dir^> & exit /b 2)
if "%VSDIR%"=="" set "VSDIR=C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools"
rem MSVC toolset pinned to 14.50 (W-HANDOFF-1210c): 14.52's STL refuses our LLVM 20 clang (STL1000, needs Clang 22). Never fall
rem back to another toolset: a different STL means a new compiler gate. FFD_MSVC_VER changes the pin (together with LLVM_ROOT).
if "%FFD_MSVC_VER%"=="" set "FFD_MSVC_VER=14.50"
dir /b /ad "%VSDIR%\VC\Tools\MSVC\%FFD_MSVC_VER%.*" >nul 2>&1 || (
  echo build.bat: the MSVC %FFD_MSVC_VER% toolset is not installed in "%VSDIR%\VC\Tools\MSVC".
  echo   Installed:
  dir /b /ad "%VSDIR%\VC\Tools\MSVC"
  echo   Add it in the Visual Studio Installer: Build Tools, Modify, Individual components,
  echo   the MSVC v%FFD_MSVC_VER% x64/x86 build tools component, side by side with the newer one.
  echo   The build does not fall back to another toolset.
  exit /b 3
)
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" -vcvars_ver=%FFD_MSVC_VER% >nul || (echo build.bat: vcvars64.bat -vcvars_ver=%FFD_MSVC_VER% failed & exit /b 3)
echo %VCToolsVersion%| findstr /b /c:"%FFD_MSVC_VER%." >nul || (echo build.bat: vcvars64 picked MSVC %VCToolsVersion%, expected %FFD_MSVC_VER%.* & exit /b 3)
echo == MSVC %VCToolsVersion%
if "%LLVM_ROOT%"=="" set "LLVM_ROOT=C:\dev\clang+llvm-20.1.8-x86_64-pc-windows-msvc"
set "PATH=%LLVM_ROOT%\bin;%PATH%"
if "%FFD_JOBS%"=="" set "FFD_JOBS=4"
if "%FFD_TEST_HOOKS%"=="" set "FFD_TEST_HOOKS=ON"
set "CC_FLAGS=-DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_LINKER_TYPE=LLD -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded"

rem SDL3 as one shared SDL3.dll (static CRT inside), used by ffd.exe and ffd113.dll alike: one SDL per process, as on
rem Android (libSDL3.so). Installed to sdl3-dll\ (the older static install in sdl3\ is left alone).
if not exist "%DEPS%\sdl3-dll\cmake\SDL3Config.cmake" (
  echo == SDL3 shared
  cmake -S "%DEPS%\sdl-src" -B "%DEPS%\sdl-build-dll" -G Ninja %CC_FLAGS% -DSDL_STATIC=OFF -DSDL_SHARED=ON ^
    -DSDL_TEST_LIBRARY=OFF -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF "-DCMAKE_INSTALL_PREFIX=%DEPS%\sdl3-dll" > "%DEPS%\sdl-configure.log" || exit /b 1
  cmake --build "%DEPS%\sdl-build-dll" -j %FFD_JOBS% > "%DEPS%\sdl-build.log" || exit /b 1
  cmake --install "%DEPS%\sdl-build-dll" > nul || exit /b 1
)

rem FFD_DEBUGINFO=1: CodeView debug info + PDBs (for llvm-symbolizer on FFD_WIN_CRASHLOG offsets); anything else turns it off
set "DBG_FLAGS="
if "%FFD_DEBUGINFO%"=="1" set "DBG_FLAGS=-g"
rem the 1.1.3 engine (ffd113.dll) is in when build.sh copied dynarmic next to the sources; said every time, so an old cache can't decide
set "V113=OFF"
if exist "%SRC%\build\third_party\dynarmic\CMakeLists.txt" set "V113=ON"
cmake -S "%SRC%" -B "%OUT%" -G Ninja %CC_FLAGS% "-DCMAKE_C_FLAGS=%DBG_FLAGS%" "-DCMAKE_CXX_FLAGS=%DBG_FLAGS%" "-DFFD_GEN_DIR=%SRC%\build\gen" "-DFFD_DEPS_DIR=%DEPS%" -DFFD_WITH_V113=%V113% "-DFFD_TEST_HOOKS=%FFD_TEST_HOOKS%" > "%OUT%-configure.log" || (type "%OUT%-configure.log" & exit /b 1)
if "%FFD_JOBS%"=="" set "FFD_JOBS=4"
cmake --build "%OUT%" -j %FFD_JOBS% || exit /b 1
