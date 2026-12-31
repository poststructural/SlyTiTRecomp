@echo off
setlocal
set "HERE=%~dp0"
for %%I in ("%HERE%..\..") do set "ROOT=%%~fI"
set "PATH=C:\Program Files\LLVM\bin;%PATH%"
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cd /d "%ROOT%\work\tmp"
clang-cl /nologo /O2 /std:c++20 /EHsc /MD /w /I"%ROOT%\ps3recomp\libs\input" /I"%ROOT%\ps3recomp\include" "%HERE%log_file_test.cpp" "%HERE%..\log_file.cpp" "%HERE%..\pad_log.cpp" "%HERE%..\bindings.cpp" "%HERE%..\settings.cpp" /Felog_file_test.exe || exit /b 1
.\log_file_test.exe
