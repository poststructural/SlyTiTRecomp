# SPU programs and lift results

Generated from work/spu_lifted/manifest.json. "Covered" is the share of the code range that ended up in lifted functions; no program had an instruction the lifter could not handle.

| program | kind | address | bytes | load | entry | functions | covered |
|---|---|---|---|---|---|---|---|
| task_B70000 | game SPU task ELF | 00B70000 | 151644 | 3000 | 3070 | 1763 | 100.0% |
| task_B95080 | game SPU task ELF | 00B95080 | 159648 | 3000 | 3070 | 2298 | 100.0% |
| task_BBC080 | game SPU task ELF | 00BBC080 | 173720 | 3000 | 3070 | 2582 | 100.0% |
| task_BE6780 | game SPU task ELF | 00BE6780 | 158616 | 3000 | 3070 | 2109 | 100.0% |
| task_C0D380 | game SPU task ELF | 00C0D380 | 169136 | 3000 | 3070 | 2470 | 100.0% |
| task_E42E80 | game SPU task ELF | 00E42E80 | 38100 | 3000 | 3050 | 736 | 100.0% |
| task_E4C380 | game SPU task ELF | 00E4C380 | 34900 | 3000 | 3050 | 1103 | 100.0% |
| task_E54C00 | game SPU task ELF | 00E54C00 | 56164 | 3000 | 3070 | 954 | 100.0% |
| task_E62780 | game SPU task ELF | 00E62780 | 97252 | 3000 | 3070 | 1749 | 100.0% |
| task_E7A380 | game SPU task ELF | 00E7A380 | 83556 | 3000 | 3070 | 1500 | 100.0% |
| spurs_kernel1 | SPURS kernel | 00020480 | 2100 | 100 | 818 | 17 | 96.9% |
| spurs_kernel2 | SPURS kernel | 00020D00 | 2116 | 100 | 848 | 16 | 100.0% |
| pm_system | SPURS system service | 30021480 | 8704 | A00 | A00 | 91 | 100.0% |
| pm_taskset | SPURS taskset | 30023680 | 7744 | A00 | A00 | 137 | 100.0% |
| pm_26300 | SPURS jobqueue/jobchain | 30026300 | 15920 | A00 | A00 | 211 | 100.0% |
| pm_2A180 | SPURS jobqueue/jobchain | 3002A180 | 15920 | A00 | A00 | 220 | 100.0% |
| pm_audio | raw block F02280, job manager (inferred) | 00F02280 | 12240 | A00 | A00 | 183 | 99.5% |
| job_C36880 | game SPU job | 00C36880 | 143200 | 4000 | 4000 | 166 | 99.6% |
| job_C59880 | game SPU job | 00C59880 | 72032 | 4000 | 4000 | 98 | 99.2% |
| job_C6B280 | game SPU job | 00C6B280 | 113376 | 4000 | 4000 | 107 | 99.1% |
| job_C86E00 | game SPU job | 00C86E00 | 104672 | 4000 | 4000 | 101 | 99.0% |
| job_CA0780 | game SPU job | 00CA0780 | 112992 | 4000 | 4000 | 101 | 99.1% |
| job_CBC180 | game SPU job | 00CBC180 | 112992 | 4000 | 4000 | 101 | 99.0% |
| job_CD7C00 | game SPU job | 00CD7C00 | 53600 | 4000 | 4000 | 145 | 99.7% |
| job_CE4E00 | game SPU job | 00CE4E00 | 108608 | 4000 | 4000 | 134 | 99.7% |
| job_CFF700 | game SPU job | 00CFF700 | 79152 | 4000 | 4000 | 243 | 99.8% |
| job_D12C80 | game SPU job | 00D12C80 | 200576 | 4000 | 4000 | 1206 | 99.9% |
| job_D43C80 | game SPU job | 00D43C80 | 147216 | 4000 | 4000 | 384 | 99.8% |
| job_D67C00 | game SPU job | 00D67C00 | 5632 | 4000 | 4000 | 101 | 99.2% |
| job_D69280 | game SPU job | 00D69280 | 38112 | 4000 | 4000 | 524 | 99.9% |
| job_D72900 | game SPU job | 00D72900 | 5248 | 4000 | 4000 | 99 | 99.1% |
| job_D73F00 | game SPU job | 00D73F00 | 183152 | 4000 | 4000 | 522 | 99.9% |
| job_DA0B00 | game SPU job | 00DA0B00 | 184928 | 4000 | 4000 | 1171 | 100.0% |
| job_DCDE00 | game SPU job | 00DCDE00 | 201680 | 4000 | 4000 | 864 | 99.9% |
| job_DFF280 | game SPU job | 00DFF280 | 155152 | 4000 | 4000 | 989 | 99.9% |
| job_E25180 | game SPU job | 00E25180 | 121808 | 4000 | 4000 | 126 | 99.4% |
| ts2_25500 | taskset2 helper | 30025500 | 1648 | 4000 | 4000 | 27 | 100.0% |
| ts2_25B80 | taskset2 helper | 30025B80 | 1808 | 4000 | 4000 | 30 | 100.0% |
| audio_mp3_sampler | game audio module | 00E8EA00 | 99072 | 4000 | 12430 | 1031 | 100.0% |
| audio_aux_master | game audio module | 00EA7D80 | 134048 | 4000 | 1AA80 | 1123 | 100.0% |
| audio_pack_mp3 | game audio module | 00EC9D00 | 114816 | 4000 | 15A08 | 1049 | 100.0% |
| audio_synth_submix | game audio module | 00EE7380 | 80832 | 4000 | EF80 | 765 | 100.0% |
| audio_core_plugins | game audio module | 00EFC200 | 20688 | 4000 | 4A00 | 263 | 100.0% |

## Regions: whole functions compiled at once

ps3recomp/tools/spu_regions.py compiles whole SPU functions with the registers in C locals and native single precision (rounding toward
zero, denormals flushed, as on the SPU), and hooks them into the lifted functions; whatever it cannot take goes on in the lifted code.
port/tools/lift_spu.py does this for the 19 job_* programs: at 0xC00 above the linked address, where the title's jobs nearly always run,
and job_CE4E00 at 0x1C800 too (work/spu_lifted/<job>/spu_regions_<offset>.c). PS3_SPU_REGIONS=0 switches them off. The 0x60-byte job
header is rewritten by SPURS and must not count as constant (--header 0x60). Tasks are left out on purpose: SPURS can suspend a task inside a
call and go on without the host's frames. Checked bit for bit against the interpreter: 689 jobs, 0 different. Not checked: saved jobs whose
input was already reused when the snapshot was taken (job_D12C80 in part, job_DCDE00 in snap9): the interpreter cannot finish those either.
