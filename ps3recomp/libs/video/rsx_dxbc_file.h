#pragma once
/* A file of the bytecode cache (PS3RECOMP_DXBC_CACHE): the DXBC container, then 16 bytes of our own, a mark and a
 * checksum of the container. Direct3D does not survive every damaged container: one cut in half ends the process
 * inside CreateGraphicsPipelineState (access violation), and one with changed bytes is refused, each time it is
 * read. A file that does not check out is not used: the program is compiled again and the file replaced. */
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define RSX_DXBC_FILE_TAIL 16u
static const char kRsxDxbcMark[8] = { 'R', 'S', 'X', 'D', 'X', 'B', 'C', '1' };

static inline uint64_t rsx_dxbc_file_sum(const void* code, size_t n)
{
    const uint8_t* p = (const uint8_t*)code;
    uint64_t h = 1469598103934665603ull;
    for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 1099511628211ull; }
    return h;
}

/* The bytes that follow the container in its file. */
static inline void rsx_dxbc_file_tail(const void* code, size_t n, uint8_t out[RSX_DXBC_FILE_TAIL])
{
    const uint64_t h = rsx_dxbc_file_sum(code, n);
    memcpy(out, kRsxDxbcMark, 8); memcpy(out + 8, &h, 8);
}

/* The container's size in a whole file as read, 0 when the file is not to be used. A container alone, as builds
 * before the checksum wrote it, passes when its own size says it is whole. */
static inline size_t rsx_dxbc_file_code(const void* file, size_t n)
{
    const uint8_t* b = (const uint8_t*)file;
    uint32_t size;
    if (!b || n < 32 || memcmp(b, "DXBC", 4)) return 0;
    memcpy(&size, b + 24, 4);
    if (size < 32) return 0;
    if (n == size) return memcmp(b + n - RSX_DXBC_FILE_TAIL, kRsxDxbcMark, 8) ? size : 0;   /* with our mark inside: the size is what is damaged */
    if (n != (size_t)size + RSX_DXBC_FILE_TAIL || memcmp(b + size, kRsxDxbcMark, 8)) return 0;
    const uint64_t h = rsx_dxbc_file_sum(b, size);
    return memcmp(b + size + 8, &h, 8) ? 0 : size;
}
