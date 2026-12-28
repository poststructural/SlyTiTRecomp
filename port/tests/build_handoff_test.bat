@echo off
rem ps3recomp's own interpreter hand-off test, built for Windows. Run each mode: handoff_test.exe <mode>
setlocal
set "HERE=%~dp0"
for %%I in ("%HERE%..\..") do set "ROOT=%%~fI"
set "PATH=C:\Program Files\LLVM\bin;%PATH%"
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist "%ROOT%\work\tmp\handoff" mkdir "%ROOT%\work\tmp\handoff"
cd /d "%ROOT%\work\tmp\handoff"
set "P=%ROOT%\ps3recomp" & set "S=%ROOT%\ps3recomp\runtime\spu"
clang-cl /nologo /O1 /UNDEBUG /MD /w /I"%P%\include" /I"%S%" /I"%P%\runtime\platform" "%S%\tests\test_spu_interpreter_handoff.c" "%S%\spu_channels.c" "%S%\spu_drain.c" "%S%\spu_lockstep.c" "%S%\spu_coherency.c" "%S%\spu_workload.c" "%S%\spurs_policy.c" "%S%\spurs_job.c" "%S%\spu_tsp_weak.c" "%S%\spu_vm_pagemap.c" "%S%\spurs_policy_blob_weak.c" "%S%\spu_interp.c" "%P%\runtime\platform\win32_compat.c" "%P%\runtime\platform\env_cache.c" "%S%\tests\fork_runtime_standins.c" /Fe:handoff_test.exe /link /STACK:33554432
