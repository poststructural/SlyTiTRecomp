@echo off
rem Links the reservation race test from the objects of the last build, without the game's lifted PPU code.
setlocal
set "HERE=%~dp0"
for %%I in ("%HERE%..\..") do set "ROOT=%%~fI"
set "PATH=C:\Program Files\LLVM\bin;%PATH%"
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist "%ROOT%\work\spurs_test" mkdir "%ROOT%\work\spurs_test"
cd /d "%ROOT%\work\spurs_test"
set "P=%ROOT%\ps3recomp"
clang-cl /nologo /c /O2 /std:c++20 /EHsc /MD /w /I"%ROOT%\work\lifted_libsre" /I"%P%\include" /I"%P%\runtime\ppu" /I"%P%\runtime\platform" /I"%P%\runtime\memory" /I"%P%\runtime\syscalls" "%HERE%resv_race_test.cpp" /Foresv_race_test.obj || exit /b 1
cd /d "%ROOT%\work\build"
"%ROOT%\.venv\Scripts\python.exe" "%HERE%spurs_test_objs.py" > "%ROOT%\work\spurs_test\objs.rsp" || exit /b 1
lld-link /nologo /machine:x64 /subsystem:console /opt:ref /opt:noicf /stack:268435456 /map:"%ROOT%\work\spurs_test\resv_race_test.map" /out:"%ROOT%\work\spurs_test\resv_race_test.exe" "%ROOT%\work\spurs_test\resv_race_test.obj" @"%ROOT%\work\spurs_test\objs.rsp" ps3recomp_sdk\ps3recomp_runtime.lib dbghelp.lib user32.lib gdi32.lib winmm.lib ws2_32.lib ole32.lib bcrypt.lib advapi32.lib shell32.lib oleaut32.lib uuid.lib oleaut32.lib "%ROOT%\third_party\sdl3\lib\SDL3-static.lib" setupapi.lib imm32.lib version.lib hid.lib dinput8.lib comdlg32.lib winspool.lib
