@echo off
setlocal
set "HERE=%~dp0"
for %%I in ("%HERE%..\..") do set "ROOT=%%~fI"
set "PATH=C:\Program Files\LLVM\bin;%PATH%"
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cd /d "%ROOT%\work\tmp"
clang-cl /nologo /O1 /Zi /std:c++20 /EHsc /MD /w "%HERE%ap_link_test.cpp" "%HERE%..\ap_view.cpp" "%HERE%..\archipelago.cpp" "%HERE%..\overlay.cpp" "%HERE%..\ap_feed.cpp" "%HERE%..\ap_world.cpp" "%HERE%..\ap_session.cpp" "%HERE%..\ap_socket.cpp" "%HERE%..\ap_link.cpp" "%HERE%..\ap_form.cpp" "%HERE%..\ap_page.cpp" /I"%ROOT%\ps3recomp\include" /I"%ROOT%\ps3recomp\libs\video" /I"%ROOT%\ps3recomp\libs\input" user32.lib gdi32.lib /Feap_link_test.exe || exit /b 1
