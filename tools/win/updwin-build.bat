@echo off
rem updwin-build.bat SOURCEFOLDER SDL_INCLUDE OUTFOLDER: the programs of updwin-test.py: fake6.exe, fake7.exe, fake8.exe (updwin-fake.c) and quiet-run.exe
rem VSDIR, LLVM_ROOT, FFD_MSVC_VER as for build.bat
setlocal
if "%~3"=="" (echo usage: updwin-build.bat SOURCEFOLDER SDL_INCLUDE OUTFOLDER & exit /b 2)
if "%VSDIR%"=="" set "VSDIR=C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools"
if "%FFD_MSVC_VER%"=="" set "FFD_MSVC_VER=14.50"
if "%LLVM_ROOT%"=="" set "LLVM_ROOT=C:\dev\clang+llvm-20.1.8-x86_64-pc-windows-msvc"
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" -vcvars_ver=%FFD_MSVC_VER% >nul || exit /b 3
if not exist "%~3\gen" mkdir "%~3\gen"
echo #define FFD_TEST_HOOKS 1 > "%~3\gen\ffd_testhooks.h"
set "F=-O1 -Wall -Werror -Wno-unused-function -D_CRT_SECURE_NO_WARNINGS -fms-runtime-lib=static"
for %%v in (6 7 8) do "%LLVM_ROOT%\bin\clang" %F% "-DFFD_APP_VERSION=\"0.9.%%v\"" -DFFD_FROM_TAG=1 "-I%~3\gen" "-I%~2" -o "%~3\fake%%v.exe" "%~1\tools\win\updwin-fake.c" -luser32 || exit /b 1
rem two stand-ins for ffd113.dll: with both functions the launcher needs, and with one of them
echo __declspec(dllexport) int ffd113_main(void) { return 0; } > "%~3\gen\main.c"
echo __declspec(dllexport) int ffd113_main(void) { return 0; } __declspec(dllexport) int ffd113_set_import(void) { return 0; } > "%~3\gen\both.c"
for %%d in (main both) do "%LLVM_ROOT%\bin\clang" -O1 -shared -fms-runtime-lib=static -o "%~3\%%d.dll" "%~3\gen\%%d.c" || exit /b 1
"%LLVM_ROOT%\bin\clang" -O2 -Wall -D_CRT_SECURE_NO_WARNINGS -fms-runtime-lib=static -o "%~3\quiet-run.exe" "%~1\tools\win\quiet-run.c" -luser32 -Wl,/subsystem:windows -Wl,/entry:wmainCRTStartup || exit /b 1
