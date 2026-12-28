@echo off
setlocal
set "HERE=%~dp0"
for %%I in ("%HERE%..\..") do set "ROOT=%%~fI"
set "PATH=C:\Program Files\LLVM\bin;%PATH%"
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cd /d "%ROOT%\work\tmp"
clang-cl /nologo /O2 /std:c++20 /EHsc /MD /w "%HERE%soft_shadows_test.cpp" "%HERE%..\soft_shadows.cpp" /Fesoft_shadows_test.exe || exit /b 1
