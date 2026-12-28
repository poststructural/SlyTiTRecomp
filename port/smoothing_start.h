/* The edge smoothing's five SPU workers get their next picture only once all of them sleep.
 *
 * Each worker is a SPURS task with one signal bit, and two things set it: the title's "start", one per picture, and Sony's task
 * barrier, which wakes its waiters with it. The title waits for worker 0's "done" word and sends the next starts at once
 * (0x60E050, 0x60E09C). Worker 0 writes that word after the last barrier, when the others may not have used their wake-up yet.
 * A start that comes then sets a bit that is set already: the worker wakes once, goes on to wait for a start that has been and
 * gone, and the other four wait for it at the first barrier for good. An SPU takes its wake-up within microseconds; a host
 * thread that Windows has taken off its core does not.
 * So: all workers in the taskset's waiting set and none in running, ready or signalled. While any wake-up is still to come its
 * sender is running, so this cannot be true too early. */
#pragma once
#include <windows.h>
#include <cstdint>
#include <cstring>

extern "C" void spu_lockline_lock(void);
extern "C" void spu_lockline_unlock(void);

/* `mask`: the workers, task 0 in bit 31 (tasks 0 to 31 only). The sets lie 16 bytes apart in one line, read under the lock of its writers. */
inline bool smoothing_workers_asleep(const uint8_t* mem, uint32_t taskset, uint32_t mask)
{
    uint32_t s[6];   /* running, ready, pending, enabled, signalled, waiting */
    spu_lockline_lock();
    for (int i = 0; i < 6; i++) { memcpy(&s[i], mem + taskset + 16 * i, 4); s[i] = _byteswap_ulong(s[i]); }
    spu_lockline_unlock();
    return (s[5] & mask) == mask && !((s[0] | s[1] | s[2] | s[4]) & mask);
}

/* Microseconds waited, or -1 when `most_ms` was not enough. */
inline int64_t smoothing_workers_wait(const uint8_t* mem, uint32_t taskset, uint32_t mask, uint32_t most_ms)
{
    if (smoothing_workers_asleep(mem, taskset, mask)) return 0;
    LARGE_INTEGER f, t, u; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&t);
    for (;;) {
        QueryPerformanceCounter(&u);
        const int64_t us = (u.QuadPart - t.QuadPart) * 1000000 / f.QuadPart;
        if (smoothing_workers_asleep(mem, taskset, mask)) return us > 0 ? us : 1;
        if (us > (int64_t)most_ms * 1000) return -1;
        if (us < 50) for (int i = 0; i < 40; i++) YieldProcessor();
        else if (us < 3000) SwitchToThread();
        else Sleep(1);
    }
}
