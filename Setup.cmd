@echo off
rem Double-click to set up the game. Gets a private copy of Python the first time, then opens the setup window.
setlocal DisableDelayedExpansion
title Sly 4 setup
if not exist "%~dp0setup\bootstrap.ps1" goto notextracted
if not exist "%~dp0setup\setup_window.py" goto notextracted
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -ExecutionPolicy Bypass -File "%~dp0setup\bootstrap.ps1"
if errorlevel 1 goto failed
exit /b 0

:notextracted
echo Setup's files are not beside this one.
echo If you opened the zip and double-clicked here, close this window, right-click the zip,
echo choose "Extract All", and start Setup.cmd in the folder that makes.
echo.
pause
exit /b 1

:failed
echo.
pause
exit /b 1
