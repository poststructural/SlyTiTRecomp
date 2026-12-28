@echo off
rem Builds and runs ps3recomp's test_savedata_list_only.c (the save list alone, without a status callback).
setlocal
set "HERE=%~dp0"
for %%I in ("%HERE%..\..") do set "ROOT=%%~fI"
set "PATH=C:\Program Files\LLVM\bin;%PATH%"
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist "%ROOT%\work\spurs_test\save_root" mkdir "%ROOT%\work\spurs_test\save_root"
cd /d "%ROOT%\work\spurs_test"
set "P=%ROOT%\ps3recomp"
clang-cl /nologo /O1 /std:c17 /MD /w /I"%P%\include" /I"%P%\runtime\ppu" /I"%P%\runtime\platform" /I"%P%\runtime\memory" /I"%P%\runtime\syscalls" "%P%\libs\system\tests\test_savedata_list_only.c" /Fesavedata_list_test.exe /link /opt:ref advapi32.lib shell32.lib user32.lib bcrypt.lib || exit /b 1
".\savedata_list_test.exe" save_root
