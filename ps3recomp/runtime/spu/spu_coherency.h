/*
 * ps3recomp - PPU <-> SPU lock-line coherence
 *
 * An SPU that issues GETLLAR holds a reservation on a 128-byte line and then
 * spins, waiting for someone else to change it. On real hardware a store by
 * ANY other processor to that line kills the reservation and raises
 * SPU_EVENT_LR on the reserving SPU, which is how a parked SPURS idle service
 * learns that the PPU has posted work. Emulated, the two halves live on
 * different host threads with nothing between them, so the SPU half alone gets
 * PUTLLC right (it compares the line before committing) while the PPU half
 * never tells anyone it wrote. The service sleeps through the signal.
 *
 * This is the missing half. Every line an SPU reserves is marked in a bitmap;
 * the PPU store paths (runtime/ppu/ppu_memory.h and runtime/ppu/ppu_loader.cpp)
 * check the bitmap, and on a hit commit the store under the same lock-line lock
 * the SPU's GETLLAR/PUTLLC transaction takes, then notify. That does two things
 * at once: the store can no longer land inside a PUTLLC's compare/commit window
 * (where it would be silently reverted), and the reserving SPU gets its event.
 *
 * The bitmap check is a shift and a load against a global that stays zero until
 * an SPU actually reserves something, so a title that never runs SPU code pays
 * one predictable branch per store.
 */

#ifndef SPU_COHERENCY_H
#define SPU_COHERENCY_H

#include "spu_context.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* SPU external event: lock-line reservation lost. */
#define SPU_EVENT_LR  0x400u

/* The lock-line lock. One process-wide spinlock serializing every lock-line
 * transaction, SPU and PPU alike: the SPU's GETLLAR snapshot and PUTLLC
 * compare-and-commit, and a PPU store or stwcx to a line some SPU has
 * reserved. The critical sections are two 128-byte memcpy and a memcmp. */
void spu_lockline_lock(void);
void spu_lockline_unlock(void);

/* Mark `ea`'s 128-byte line as SPU-reserved and remember `ctx` as a possible
 * reservation holder. Called from the SPU's GETLLAR with the lock held.
 *
 * Lines are marked and never unmarked. A line the SPURS kernel reserves is
 * reserved again microseconds later, so unmarking would buy nothing; a stale
 * mark costs one locked PPU store to a line the kernel owns anyway. */
void spu_coh_reserve(spu_context* ctx, uint32_t ea);

/* Called by GETLLAR before it copies the line, WITHOUT the lock-line lock: marks
 * a line nobody has reserved yet, and returns once every PPU store-conditional
 * that found it unmarked has finished (see spu_coherency.c). */
void spu_coh_first_mark(uint32_t ea);

/* GETLLAR fast path: publish ctx's reservation of ea WITHOUT the lock-line
 * lock, when ctx is already a registered holder and ea's line already marked.
 * Returns 0 when the caller must take the lock and call spu_coh_reserve
 * instead. On 1 the caller copies the line, also without the lock. */
int spu_coh_reserve_fast(spu_context* ctx, uint32_t ea);

/* A count per line (hashed), odd while a writer that holds the lock-line lock
 * is storing into it. The unlocked copy above reads it before and after: a copy
 * a commit ran into can be half old and half new, which no hardware GETLLAR
 * returns. Its PUTLLC would fail, but a SPURS taskset's scheduler checks the
 * line's sets against each other first and halts its SPU. */
#define SPU_COH_SEQ_SLOTS 1024u
extern uint32_t g_spu_coh_seq[SPU_COH_SEQ_SLOTS];
static inline uint32_t* spu_coh_seq_slot(uint32_t ea) { return &g_spu_coh_seq[(ea >> 7) & (SPU_COH_SEQ_SLOTS - 1u)]; }
static inline void spu_coh_write_begin(uint32_t ea)
{
    uint32_t* s = spu_coh_seq_slot(ea);
    __atomic_store_n(s, __atomic_load_n(s, __ATOMIC_RELAXED) + 1u, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_RELEASE);
}
static inline void spu_coh_write_end(uint32_t ea)
{
    uint32_t* s = spu_coh_seq_slot(ea);
    __atomic_store_n(s, __atomic_load_n(s, __ATOMIC_RELAXED) + 1u, __ATOMIC_RELEASE);
}
/* A finished write of one word, by a writer that holds the lock-line lock: the count moves on and stays even. One such
 * write cannot be seen half done, but two in a row can be seen in the wrong order by a copy that read the first one's
 * word before it and the second one's after it. cellSpursJoinTask2 clears a task's running bit and then its enabled
 * bit; a copy with the first set and the second clear makes the taskset's scheduler halt its SPU. */
static inline void spu_coh_wrote(uint32_t ea)
{
    uint32_t* s = spu_coh_seq_slot(ea);
    __atomic_store_n(s, __atomic_load_n(s, __ATOMIC_RELAXED) + 2u, __ATOMIC_RELEASE);
}
static inline uint32_t spu_coh_read_begin(uint32_t ea) { return __atomic_load_n(spu_coh_seq_slot(ea), __ATOMIC_ACQUIRE); }
/* Nonzero: the copy since spu_coh_read_begin is one a writer was not in. */
static inline int spu_coh_read_ok(uint32_t ea, uint32_t seq)
{
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    return !(seq & 1u) && __atomic_load_n(spu_coh_seq_slot(ea), __ATOMIC_RELAXED) == seq;
}

/* Is `addr`'s line marked? The PPU store fast path -- a range-free O(1) bitmap
 * lookup guarded by a global that is zero until the first GETLLAR. */
int spu_coh_is_reserved(uint32_t addr);

/* PS3RECOMP_SPU_LIVE_HOLDERS=1 (default off): count, per line, the contexts
 * that may hold a reservation on it, so a write to a line no SPU holds now
 * skips the walk over every registered context. spu_coh_reserve and
 * spu_coh_reserve_fast count the caller; the caller ends the count with
 * spu_coh_live_end on its own thread once its reservation is consumed (PUTLLC
 * either way, PUTLLUC). Off, all three are no-ops. */
int  spu_coh_live_enabled(void);
void spu_coh_live_end(spu_context* ctx);
extern unsigned long g_spu_coh_live_skips;   /* notifies that skipped the walk */

/* A store by the PPU landed on `ea`'s line. Raise SPU_EVENT_LR on every SPU
 * whose live reservation covers it, drop that reservation, and wake the host
 * thread in case it is parked in `rdch SPU_RdEventStat`.
 *
 * Expects the lock-line lock held, so that the store this is reporting and the
 * reservation state it clears are seen by an SPU's PUTLLC as one transaction. */
void spu_coh_notify_write(uint32_t ea);
/* Remove a context from the reserving set. MUST be called before a
 * transient (stack-allocated) spu_context goes out of scope. */
void spu_coh_unregister(spu_context* ctx);
void spu_coh_forget_range(uintptr_t lo, uintptr_t hi);  /* thread exit */
/* As above, but leaves `self`'s own reservation alone: an SPU's own MFC
 * write does not cost it its reservation on hardware. */
void spu_coh_notify_write_except(uint32_t ea, const void* self);

/* Scoped host waiters for real writes to a guest 128-byte line. Add, remove,
 * and callbacks all run under the lock-line lock. A watch remains caller-owned
 * until remove returns; callbacks must not re-enter coherence or alter watches.
 * They may wake a host waiter, but must not manufacture guest state. */
typedef struct spu_coh_watch {
    uint32_t line;
    void (*wake)(void* opaque);
    void* opaque;
    struct spu_coh_watch* next;
} spu_coh_watch;
void spu_coh_watch_add(spu_coh_watch* watch, uint32_t ea,
                       void (*wake)(void*), void* opaque);
void spu_coh_watch_remove(spu_coh_watch* watch);

/* Count of LR events delivered. A parked SPURS service that never wakes with
 * this at zero is a coherence miss; nonzero moves the question downstream. */
extern unsigned long g_spu_lr_raise;

#ifdef __cplusplus
}
#endif

#endif /* SPU_COHERENCY_H */
