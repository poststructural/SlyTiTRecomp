/*
 * rsx_surface_sync.h -- what the GPU drew, for a 2D copy that reads it.
 *
 * On the console a render target is memory: a title draws a picture, has the
 * RSX copy it to main memory (NV3089, cellGcmSetTransferImage) and lets its
 * SPUs work on the copy. Here the picture is a host texture and the walker
 * copies guest memory, which never held it. So the walker asks the draw
 * engine first: `skip` says whether the copy may be left out (below), `read` puts the surfaces a copy is about to read into guest
 * memory, once per picture, and `written` tells the engine that a copy has
 * put something newer there, so that an old picture is never written over it.
 *
 * The walker (cellGcmSys.c) and the draw engine (rsx_draw_engine.c) meet here
 * for the reason given in rsx_query_fence.h: each is also compiled into tests
 * without the other. Both run on the walker's thread.
 */
#ifndef RSX_SURFACE_SYNC_H
#define RSX_SURFACE_SYNC_H

#include <stdint.h>

#if defined(_MSC_VER) || defined(__MINGW32__)
#  define RSX_SS_SHARED __declspec(selectany)
#else
#  define RSX_SS_SHARED __attribute__((weak))
#endif

/* Stores `len` bytes of guest memory as the RSX would (rsx_tiling.h). */
typedef void (*rsx_surface_store_fn)(uint32_t location, uint32_t offset, const uint8_t* src, uint32_t len);

typedef struct {
    /* `rows` rows of `row_bytes`, `pitch` apart, from (location, offset) on. */
    void (*read)(uint32_t location, uint32_t offset, uint32_t pitch, uint32_t row_bytes, uint32_t rows,
                 rsx_surface_store_fn store);
    /* Before the copy: a surface it covers in part gets the rest from the GPU. */
    void (*written)(uint32_t location, uint32_t offset, uint32_t pitch, uint32_t row_bytes, uint32_t rows,
                    rsx_surface_store_fn store);
    /* An unscaled copy, asked before the other two: 1 when nothing needs it and the
     * engine has noted what it stood for. Those are the picture's way to the
     * title's SPU edge smoothing and back while the port smooths instead. */
    int (*skip)(uint32_t src_location, uint32_t src_offset, uint32_t src_pitch, uint32_t row_bytes, uint32_t rows,
                uint32_t dst_location, uint32_t dst_offset, uint32_t dst_pitch);
} rsx_surface_sync;

RSX_SS_SHARED rsx_surface_sync g_rsx_surface_sync = { 0 };

#endif /* RSX_SURFACE_SYNC_H */
