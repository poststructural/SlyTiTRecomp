@echo off
setlocal
set "HERE=%~dp0"
for %%I in ("%HERE%..\..") do set "ROOT=%%~fI"
set "PATH=C:\Program Files\LLVM\bin;%PATH%"
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cd /d "%ROOT%\work\tmp"
clang-cl /nologo /O2 /std:c++20 /EHsc /MD /w "%HERE%diag_test.cpp" "%HERE%..\diag.cpp" /I"%HERE%.." /I"%ROOT%\ps3recomp\runtime\ppu" /I"%ROOT%\ps3recomp\include" /I"%ROOT%\work\lifted" /Fediag_test.exe /link user32.lib gdi32.lib || exit /b 1
