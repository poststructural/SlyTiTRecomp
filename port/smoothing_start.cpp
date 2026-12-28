/* The title's "start" to its edge smoothing workers (0x60E09C), sent once they all sleep: smoothing_start.h says why.
 * r3 is the smoothing's block: worker count at +0, taskset at +8, the address of the task numbers at +0xC.
 * SLY4_SMOOTH_WAIT=0 sends it at once, as the title does; SLY4_SMOOTH_WAIT_LOG=1 prints a count every 600 starts.
 * Lifted with --hook 0x60E09C (docs/HANDOFF.md): func_0060E09C is this one, func_0060E09C_lifted the title's. */
#include "smoothing_start.h"
#include "ppu_recomp.h"
#include <cstdio>
#include <cstdlib>

void func_0060E09C_lifted(ppu_context* ctx);

void func_0060E09C(ppu_context* ctx)
{
    static const char* off = getenv("SLY4_SMOOTH_WAIT");
    static const char* log = getenv("SLY4_SMOOTH_WAIT_LOG");
    const uint32_t block = (uint32_t)ctx->gpr[3];
    const uint32_t count = vm_read32(block);
    if (!(off && *off == '0') && count && count <= 32) {
        const uint32_t ids = vm_read32(block + 0xC);
        uint32_t mask = 0; bool known = true;
        for (uint32_t i = 0; i < count; i++) { const uint32_t id = vm_read32(ids + 4 * i); if (id < 32) mask |= 0x80000000u >> id; else known = false; }
        const int64_t us = known ? smoothing_workers_wait(vm_base, vm_read32(block + 8), mask, 1000) : 0;
        if (us < 0) fprintf(stderr, "[smoothing] the workers were not all asleep after 1 s; starting them as the title would\n");
        static uint32_t n, waited; static int64_t most, sum;   /* one thread draws */
        n++; if (us > 0) { waited++; sum += us; if (us > most) most = us; }
        if (log && *log == '1' && n % 600 == 0) fprintf(stderr, "[smoothing] %u starts, waited for the workers %u times, %lld us together, longest %lld us\n", n, waited, (long long)sum, (long long)most);
    }
    func_0060E09C_lifted(ctx);
}
