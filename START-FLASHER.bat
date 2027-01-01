@echo off
rem Starts the C5CYD flasher page in your browser. Nothing is installed on the PC.
title C5CYD flasher
cd /d "%~dp0"
if not exist "flasher\start-flasher.py" goto notunpacked
py -3 -c "" >nul 2>nul
if not errorlevel 1 (
  py -3 "flasher\start-flasher.py"
  goto end
)
python -c "" >nul 2>nul
if not errorlevel 1 (
  python "flasher\start-flasher.py"
  goto end
)
echo.
echo Python was not found on this PC. Install it from https://www.python.org/downloads/
echo and then double-click this file again.
goto end
:notunpacked
echo.
echo The flasher folder is not next to this file.
echo Right-click the zip file, choose "Extract All", and double-click the file in the new folder.
:end
echo.
pause
