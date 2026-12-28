@echo off
rem Release build with clang-cl and Ninja. Run from anywhere; output in work\build.
rem   build.bat            configure and build
rem   build.bat <target>   ninja target or flags, for example -k 0
setlocal
set "HERE=%~dp0"
for %%I in ("%HERE%..") do set "ROOT=%%~fI"
set "VS=C:\Program Files\Microsoft Visual Studio\18\Community"
set "CMAKEX=%VS%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
set "NINJA=%VS%\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe"
set "PATH=C:\Program Files\LLVM\bin;%PATH%"
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if "%JOBS%"=="" set JOBS=12
"%CMAKEX%" -S "%ROOT%\port" -B "%ROOT%\work\build" -G Ninja -DCMAKE_MAKE_PROGRAM="%NINJA%" ^
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl ^
  -DPS3RECOMP_DIR="%ROOT%\ps3recomp" -DPS3RECOMP_X86_LEVEL=x86-64-v3 -DRECOMP_DIR="%ROOT%\work\lifted" ^
  -DLIBSRE_DIR="%ROOT%\work\lifted_libsre" -DLIBSRE_IMAGE="%ROOT%\work\libsre\libsre_image.bin" ^
  -DPS3RECOMP_PAD_SDL3=ON -DPS3RECOMP_SDL3_STATIC=ON -DSDL3_DIR="%ROOT%\third_party\sdl3\cmake" ^
  -DSPU_DIR="%ROOT%\work\spu_lifted" -DPython3_EXECUTABLE="%ROOT%\.venv\Scripts\python.exe" || exit /b 1
"%NINJA%" -C "%ROOT%\work\build" -j %JOBS% %*
