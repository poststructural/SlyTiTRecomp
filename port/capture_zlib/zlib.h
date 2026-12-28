/* Not zlib: the handful of its calls that ps3recomp's frame capture and replay make (libs/video/rsx_capture.c,
 * runtime/host/rsx_replay.c, the shader text store in rsx_draw_engine.c), on plain uncompressed files, so that both
 * can be built on a PC without zlib. Captures written with it are read by it only. */
#pragma once
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef FILE* gzFile;
typedef long long z_off_t;
typedef unsigned long uLongf;
typedef unsigned char Bytef;
#define Z_OK 0
static __inline gzFile gzopen(const char* p, const char* m)
{
    FILE* f = fopen(p, m[0] == 'r' ? "rb" : "wb");
    if (f) setvbuf(f, NULL, _IOFBF, 1u << 20);
    return f;
}
static __inline int gzwrite(gzFile f, const void* p, unsigned n) { return (int)fwrite(p, 1, n, f); }
static __inline int gzread(gzFile f, void* p, unsigned n)        { return (int)fread(p, 1, n, f); }
static __inline int gzclose(gzFile f)                            { return fclose(f); }
static __inline int gzbuffer(gzFile f, unsigned n)               { (void)f; (void)n; return 0; }
static __inline z_off_t gzseek(gzFile f, z_off_t o, int w)       { return _fseeki64(f, o, w) ? -1 : _ftelli64(f); }
static __inline uLongf compressBound(uLongf n)                   { return n; }
static __inline int compress2(Bytef* d, uLongf* dn, const Bytef* s, uLongf n, int l)
{ (void)l; if (*dn < n) return -5; memcpy(d, s, n); *dn = n; return Z_OK; }
static __inline int uncompress(Bytef* d, uLongf* dn, const Bytef* s, uLongf n)
{ if (*dn < n) return -5; memcpy(d, s, n); *dn = n; return Z_OK; }
