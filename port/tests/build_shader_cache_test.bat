@echo off
setlocal
set "HERE=%~dp0"
for %%I in ("%HERE%..\..") do set "ROOT=%%~fI"
set "PATH=C:\Program Files\LLVM\bin;%PATH%"
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist "%ROOT%\work\tmp" mkdir "%ROOT%\work\tmp"
cd /d "%ROOT%\work\tmp"
clang-cl /nologo /O2 /std:c++20 /EHsc /MD /w /I"%ROOT%\ps3recomp\libs\video" "%HERE%shader_cache_test.cpp" "%HERE%..\shader_cache.cpp" /Feshader_cache_test.exe || exit /b 1
.\shader_cache_test.exe
