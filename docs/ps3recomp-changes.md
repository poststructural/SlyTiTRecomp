# ps3recomp changes

## Made (local branch sly4-boot in the ps3recomp clone, included in this repository)
- 7331fdb edat.c: 64-bit seeks and stat on Windows. Proven with a made-up 2.25 GB self-keyed file: the old code fails,
  the new one decrypts it and serves the cached copy on the second open. Not needed for our boot, since RPCS3 already
  decrypted the archive.
- 2e73fe3 cellMsgDialogOpenErrorCode implemented. It logs the error code and answers OK by itself, like ps3recomp's
  other OK dialogs, so nothing is drawn. The dialog test, extended for it, passes.

- d30172e SPU_OVL_LOG=<n>: how many SPU overlay loads are printed (default still 32). From the first launch: the 32
  lines were spent while files were unpacked, so the log could not show whether the job-chain module loaded at the hang.

- d562eaa Lost update, store-conditionals (spu_coherency.c/.h, spu_channels.c GETLLAR, ppu_loader.cpp). A stwcx./stdcx. that
  tested a line's SPU mark just before the line's first reservation could commit inside a PUTLLC's compare and copy, and was
  erased. GETLLAR now marks a new line first and waits for those already past the test.
- 9fb42ff Same window for plain stores (spu_channels.c): PUTLLC writes only the doublewords it changes, by compare-and-swap.

Proof for the last two, unmodified runtime against fixed (port/tests/resv_race_test.cpp, spurs_test with SPURS_FRESH):
| test | before | d562eaa | both |
|---|---|---|---|
| store-conditionals lost, 4,000,000 first uses | 7,266 | 0 | 0 |
| plain stores lost, 4,000,000 first uses | 4,371 | 0 to 4 | 0 (6 runs) |
| event-flag wait hangs, 400 processes of 2,000 jobs | 82 | 0 | 0 (also 0 of 400 at longer delays) |
On lines reserved before, nothing was lost in any version. ps3recomp's test_spu_coherency: 195 passed before and after. Of 50
related tools/test_*.py, 46 skip on Windows; 2 pass and 2 fail, the same before and after.

Seen, not changed: the lifter emits vector stores and dcbz as raw memory writes, without the coherence path, so an SPU is
not told about them. A waiting SPU re-reads its line every 1 to 10 ms, so this costs delay, not a hang, as far as read.

- 5aaf210 PS3_HLE_TRACE_SKIP=<nid>,...: imports left out of the call trace, and the trace names the thread. Logging only.
- f9c28c4 ppu_hle.cpp: stack arguments (9 to 16) are copied when a loaded PRX is called on the lowered stack. From run_002: the
  job chain was never created. spurs_test through the dispatcher: 40 of 40 hang before, 0 of 300 after. Not yet run in the game.
- 33fc9c6 ppu_hle.cpp: with PS3_HLE_TRACE, [HLEERR] names the first 400 PRX calls that return 0x8041xxxx. Checked by taking
  f9c28c4 out for one build: it names 3548F483 first. Logging only.
- 99a09db rsx_draw_engine.c/.h, rsx_d3d12_engine.c: a clear of some colour channels leaves the others alone. Asked for in the
  from sly4-port's FASE7.md 7c. masked_clear_test: 18 checks fail before, 0 after.
- 401849e ppu_hle.cpp: [HLEERR] covers native and unresolved imports too; [PTRLEAK] shows real host pointers only. Logging only.
- 8734b9d rsx_draw_engine.c: RSX_TRACE_FIRST=<n> logs the first n draws and clears. Logging only.
- 67ad2a5 cellGcmSys.c, rsx_draw_engine.c, rsx_query_fence.h: report addresses are guest addresses and measured counts land there.
  gcm_reports: 6 checks fail before, 16 of 16 pass after. From a test, not a launch.
- b73497f cellGcmSys.c, rsx_draw_engine.c, rsx_surface_sync.h (new): an NV3089 copy that reads a render target gets the GPU's
  picture. blit_test: 6 checks fail before, 0 after. From a test; run_003 used it.
- 98f65c6 spu_coherency.c/.h, spu_channels.c, spu_dma.h: GETLLAR's unlocked copy is never half old, half new. From run_003: the
  taskset scheduler halted its SPU. The window is ps3recomp's own; 9fb42ff made it wider.
- 1385f29 rsx_draw_engine.c/.h, rsx_d3d12_engine.c: a 2D copy into a render target reaches the GPU's image. From a test.
- 2238492 lv2_register.c, lv2_syscall_table.h: syscall 252 disconnects the port. From run_003's log ("stub"). Its error codes for a
  port that is not connected are not known here: it answers CELL_OK.
- fb8fe3b rsx_d3d12_engine.c: a clear of all channels stays inside the scissor. From a test.
- a87bf0e rsx_draw_engine.c: [draw-stats] counts and times the picture copies. Log only.
- 5cb4ade runtime/syscalls/sys_fs.c: raw file calls use ppu_vfs_root. From run_004's log; fs_root_test fails before, passes after.
- c9c4e14 rsx_draw_engine.c: a B8 texture is not the 32-bit target that had its memory. From a test (1 check fails before).

run_002 showed that d562eaa and 9fb42ff did not cause the hang; they stay as fixes for a fault proven in the tests above.

The first two did not come from a launch.
- 69ebaba Thread dumps can list every SPU and write its local store; a task program's first run is logged. Logging only.
- daadd8a Interpreted code above LS 0x10000 hands back to lifted code (spu_channels.c, spu_indirect_branch). Before, a top-level run
  ended with the SPU still marked running. test_spu_interpreter_handoff: 3 new modes fail before, all 19 pass after. It also stopped the
  game in run_005; reproduced with the game's job in port/tests/job_compare.py.

Speed, squares and the loading standstill (runs 006 to 010; tests in libs/video/tests/test_gcm_frame_waits.c, all modes pass):
- 177603e cellGcmGetVBlankCount: reading it no longer adds a vblank. The cause of the 4x to 5x game speed.
- 3172cfb an SPU write to the label an ACQUIRE waits on wakes the walker at once. The same commit also carries a diagnostic by mistake
  (git commit -a): SPU_STATE_DIR=<dir> saves registers and local store on missed code and faults (spu_channels.c, spu_lifted_thread.c).
- 4a5f286 GCM_FLIP_LABEL=1: libgcm's flip label is up from a VSYNC flip to the next vblank, so the title's wait-for-flip waits.
- b8b6d2d GCM_SEMA_ACQUIRE_MS limits each wait on its own. Before, one start time served all: false "gave up" lines in run_007.
- 28fe4c6 test only: the buffer-full callback while the RSX waits on a label (the reason port/main.cpp sets GCM_FIFO_SEGMENT).
- 8d5ee5d rsx_capture.c/.h: "%d" in RSX_CAPTURE and a trigger file: several captures per run. Diagnostic.
- a902543 a Z16 shadow map read as DEPTH16 or G8B8 is a copy of the depth drawn, from any row of its surface. Before, zeros: everything
  near was in shadow. test_rsx_draw_engine: 5 checks fail before, 214 of 214 pass after. D3D12 only (depth_snapshot_z16).
- 6813fa9 cellSaveDataListLoad2/ListSave2: a list callback may finish without a funcStat. The game's save list does that.
- d5ff9fd GCM_FLIP_LABEL_LATE=1 (with GCM_FLIP_LABEL, off by default): a vblank that found no flip waiting is owed to the next flip, at most
  one, so that a flip a little late does not wait a whole vblank more. Never more flips than vblanks. New mode "late" in test_gcm_frame_waits.
- 9a04c94 such a flip wakes the walker, which had gone to sleep for up to 4 ms at the flip. The new check fails without it; all 8 modes pass.
- 5bb7ee4 tools/spu_regions.py: --placement (code that runs above its linked address; the hook steps aside at any other place) and --header
  (bytes the loader rewrites are not constants). test_spu_regions.py runs each program at two places: 60 seeds before --header, 12 after, 0
  failed. In the game: rat fight 42 to 59.7 fps. port/tests/job_compare.py: 0 different on 110 jobs of snap5 and 579 of snap9.
- 86adc16 every announced PPU, HLE and DMA write to a reserved line moves the count an unlocked GETLLAR checks. Before, a copy could show the
  second of two PPU writes without the first, and the taskset scheduler halted its SPU: the freeze of runs 083, 095 and 103.
  resv_race_test join: 814, 1,081 and 843 bad copies before, 0 in three runs after.
- 7a137fe the D3D12 engine applies the polygon offset (NV4097 0x0A60..0x0A7C); it was dropped, so surfaces shaded themselves in stripes.
  port/tests/depth_bias_test.c: 6 checks fail before, 0 after. In the game: trampoline, crate and wooden barrel (shadow_fix_before_after_126.png).
- d9a7ff6 a target that a 2D copy has written over since it was drawn is used only for a texture of its own size and pitch; anything else reads
  the memory. Also: a second copy in one frame is seen. port/tests/blit_test.c: 5 checks fail before, 0 after. In the game: the hot air over a
  torch was a black panel (torch_fix_before_after_126_127.png).
- 005e571 the same without a walk of the whole texture cache at every copy. blit_test: 0 fail. In the game: Japan holds 60.
- (2027-01-01) a texture smaller than the target at its address, with the same pitch, is a copy of the target's top-left corner (color_corner, D3D12
  only). Before, the whole target was bound: the blur of Rioichi's run, 160x90 where a 320x180 target was kept, turned the screen black but for a
  quarter. port/tests/blit_test.c: 3 checks fail before, 0 after. In the game: 30, 60, and 60 with 2x and SMAA.
- 5d0590a RSX_PICK also prints the format, filter and wrap of each texture unit. Diagnosis only.
- 864b6eb RSX_SHADOW_PAIRS=<fp-struct> lists the draws that read one shadow map both compared and as plain colour. Diagnosis only (rsx_replay).
- 19f67a4 SPU_LINE_RING=<hex address> keeps the last 1024 writes of one lock line and prints them when an ACQUIRE gives up. Diagnosis only, off without the setting.
- 038caea SPU_LLAR_JITTER=<hex address>,<one in n>,<us> holds up GETLLARs of one line. Test only, off without the setting.
- 2026-12-27, jumps and hacking-game ships at 60: nothing changed in ps3recomp. Both are in port/ (jump_step.cpp, ship_sway.cpp) and replace functions the game calls through pointers,
  so a relift needs no extra --hook for them.

- b44c268 cellAudio counts the blocks it mixes (g_audio_blocks_mixed), so that tests can stamp picture events with the sound's clock.
- 88824b1 SPU thread option DEC_SYNC_TB (lv2_register.c, spu_channels.c). SPURS asks for it on its six threads (option 0x2, seen in the log);
  it was ignored, so each SPU's decrementer started at 0 at its own first read. The game's sound library then reported "BRB OUTPUT DRIVER
  DEADLINE MISS", 535 ms late, 180 times a second from 53.9 s of a new game to the end at 302 s (run 272). With the option: none, in the
  same new game at 60 (run 274, 145 s) and at 30 (run 275, 280 s). The sound itself was never seen to suffer: no gaps and no underruns
  either way. SPU_NO_DEC_SYNC=1 turns it off. Bench on it: signal 6 of 6, detach 200 of 200, handoff 19 of 19.
- cd92ce7 cellGcmSys: g_gcm_flip_label_late can be switched while the game runs (frame rate in the menu). -1, the default, reads GCM_FLIP_LABEL_LATE as before.
- 2dea0df cellSaveData: ps3_savedata_hold() says 1 when no save is in flight, and from then on none can start. Used by Quit Game and by the window's X.
- e87dafe rsx_host_mouse: rsx_host_window_close_ask() lets the port keep the window open while a save is being written. Without it nothing changes.
- 736e66a cellSaveData: SAVEDATA_SLOW_MS=<n> holds a save in flight before its first byte. Tests only, off without the setting.

- dd6edc1 cellPad: a port can put its own bindings between a controller and the game (cellPad_set_map), change the dead zone while running (cellPad_set_deadzone) and
  fill the four sensor words (cellPad_set_motion); a pad's accelerometer is read through SDL. Without a port's functions nothing changes. libs/input/tests/test_pad_motion.c.
- c7ca34c Direct3D 12 engine: RSX_SMOOTH=fxaa|smaa|off smooths a colour target in place where a title copies its own CPU-smoothed picture back over it;
  title, the default, keeps the title's. g_rsx_smooth switches it live. SMAA 1x ultra from third_party/smaa (gen_smaa_hlsl.py makes smaa_hlsl.h).
- 04caf80 g_rsx_fp_rewrite: a port can edit the translation of one fragment program, by its structural id. Without a port's function nothing changes.
- a6f36d8 RSX_BOUNDS_LOG names the draws that use the depth-bounds test; RSX_SHADOW_PAIRS also prints wrap and border. Tests only.
- 8e851a5 Direct3D 12 engine: the depth-bounds test, which it dropped. Pipelines that use it carry a flag in their description (and so in their key), are built as a
  pipeline state stream, and get their bounds with OMSetDepthBounds, set again after each new list or target change. PS3RECOMP_ENG_DEPTH_BOUNDS=0 switches it off.
- b867e6c The same test inside the fragment program, for a card or driver without it (PS3RECOMP_ENG_DEPTH_BOUNDS=shader forces it).
  Sly 4 uses the test for one thing: its shadows from above are drawn in two passes, near and far, and each may only touch its own range of depth.
  port/tests/depth_bounds_test.c; 148 saved pictures: the card's test and the fallback give the same picture at 1x and 2x.
- Direct3D 12 engine: the bytecode cache survives damage. Each .dxbc gets a checksum behind it and is compiled again when it does not match (rsx_dxbc_file.h);
  before, a file cut in half ended the process in CreateGraphicsPipelineState. Half an entry at the end of pipelines.bin is taken off. Files of earlier builds still count.
  port/tests/shader_cache_test.cpp.
- SPU_GROUP_ABOVE_NORMAL=<prefix> (lv2_register.c, Windows): the SPU groups whose name starts with it run one step above normal priority. The port sets it to
  ApeSpurs_1SPU, the one SPU thread that runs all five sound programs. SPU_GROUP_ABOVE_NORMAL=none, which matches no group, switches it off.

## Full list as first proposed

| file:line | change | reason |
|---|---|---|
| libs/filesystem/edat.c:595, 610 | _fseeki64 on Windows | long is 32 bits; a seek past 2 GB fails, so a 9.8 GB .edat stops partway. Tested with a 9.8 GB sparse file. |
| libs/filesystem/edat.c:682-683 | _stat64 on Windows | stat() returns EOVERFLOW past 2 GB, so the .dec cache is never seen as valid and the file is decrypted again on every open. Same test. |
| templates/project/main.cpp:461, after derive_vfs_root | call cellGame_init_from_paramsfo | otherwise every game reports title id BLES00000 and disc type; tests/boot_main.cpp does call it. Fixed in our own main.cpp. |
| tools/spu_program_pipeline.py:33 | accept more than one executable segment, and data words inside code | it refuses all 12 SPU ELFs; port/tools/lift_spu.py works around it. |
| libs/system/cellMsgDialog.c (cellMsgDialogOpenErrorCode is missing) | implement it, or return an error | returns 0 without ever calling back; the game then waits for a dialog that never closes. |
| runtime/ppu/ppu_fs.cpp:208 | no hard-coded D:/recomp/tools/rpcs3/dev_flash default | set PS3_DEV_FLASH for now. |
| mmapper unmap/free (runtime/ppu/ppu_sysprx.cpp:1366-1368) | real implementation later | no-ops; may matter if the game reuses freed memory. Inferred. |
| libs/video/cellGcmSys.c cellGcmGetTimeStamp | return the report's timestamp | returns the host's time now. By reading. Left on purpose. |
