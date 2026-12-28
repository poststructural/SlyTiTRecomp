@echo off
rem For launchers: the whole setup without a window. Options and exit codes are engine.py's.
setlocal DisableDelayedExpansion
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -ExecutionPolicy Bypass -File "%~dp0bootstrap.ps1" -FetchOnly
if errorlevel 1 exit /b 4
"%~dp0..\setup-work\python\python.exe" -I "%~dp0engine.py" %*
exit /b %errorlevel%
