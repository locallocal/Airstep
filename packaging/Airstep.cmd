@echo off
setlocal
cd /d "%~dp0"
where py.exe >nul 2>&1
if errorlevel 1 (
    python.exe -B -m airstep --tray --open
) else (
    py.exe -3 -B -m airstep --tray --open
)
if errorlevel 1 pause
