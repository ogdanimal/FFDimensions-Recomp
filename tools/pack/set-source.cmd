@echo off
rem Double-click: fills release\pack-source.txt with the pixel art pack's addresses, size and checksums (docs\orch\DOWNLOAD.md section 9).
rem It asks for everything; nothing is taken from the command line. The setting for scripts is only for this one run.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0set-source.ps1"
echo.
pause
