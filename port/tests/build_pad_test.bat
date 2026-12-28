@echo off
rem The pad backend against SDL's own virtual controllers (no hardware): ps3recomp's test. Output in work\pad_test.
setlocal
for %%I in ("%~dp0..\..") do set "ROOT=%%~fI"
set "PATH=C:\Program Files\LLVM\bin;%PATH%"
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist "%ROOT%\work\pad_test" mkdir "%ROOT%\work\pad_test"
cd /d "%ROOT%\ps3recomp"
clang -std=gnu17 -w -DPS3RECOMP_PAD_USE_SDL3 -fms-runtime-lib=dll -I include -I "%ROOT%\third_party\sdl3\include" libs\input\tests\test_pad_sdl3_virtual.c "%ROOT%\third_party\sdl3\lib\SDL3-static.lib" -luser32 -lgdi32 -lwinmm -limm32 -lole32 -loleaut32 -lversion -luuid -ladvapi32 -lsetupapi -lshell32 -lhid -ldinput8 -o "%ROOT%\work\pad_test\pad_test.exe"
