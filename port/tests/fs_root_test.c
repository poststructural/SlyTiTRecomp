/* The title's own raw sys_fs calls (Bink: 007B96A0 -> syscall 801) on a file of the installed game,
 * from a working directory that is not the game's folder, as in run_004.
 *   fs_root_test <folder with PS3_GAME>   */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include "ppu_context.h"
uint8_t* vm_base;                        /* what main.cpp and the lifted game would define */
unsigned ppu_boot_frames_presented(void) { return 0; }
struct { uint64_t addr; void* fn; } function_table[1];
const size_t function_table_count = 0;
extern const char* ppu_vfs_root;
void cellGame_init_from_paramsfo(const char* sfo);
int64_t sys_fs_open(ppu_context*), sys_fs_read(ppu_context*), sys_fs_lseek(ppu_context*), sys_fs_close(ppu_context*);
static uint32_t rd32(uint32_t a) { uint8_t* p = vm_base + a; return p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static int fails;
static void check(int ok, const char* what) { printf("[%s] %s\n", ok ? "PASS" : "FAIL", what); fails += !ok; }
int main(int argc, char** argv)
{
    static ppu_context c;
    static char sfo[600], host[600];
    setvbuf(stdout, NULL, _IONBF, 0);
    vm_base = VirtualAlloc((void*)0x1000000000ull, 0x100000000ull, MEM_RESERVE, PAGE_READWRITE);
    VirtualAlloc(vm_base + 0x10000000, 0x2000000, MEM_COMMIT, PAGE_READWRITE);
    ppu_vfs_root = argv[1];
    snprintf(sfo, sizeof sfo, "%s/PS3_GAME/PARAM.SFO", argv[1]);
    cellGame_init_from_paramsfo(sfo);
    const char* guest = "/dev_hdd0/game/NPUA80875/USRDIR/Movies/SanzaruSplash.bik";
    strcpy((char*)vm_base + 0x10000000, guest);
    c.gpr[3] = 0x10000000; c.gpr[4] = 0; c.gpr[5] = 0x10001000;
    const int64_t rc = sys_fs_open(&c);
    printf("open %08X\n", (uint32_t)rc);
    check(rc == 0, "sys_fs_open finds the movie");
    if (rc) return 1;
    const uint32_t fd = rd32(0x10001000);
    snprintf(host, sizeof host, "%s/PS3_GAME/USRDIR/Movies/SanzaruSplash.bik", argv[1]);
    FILE* f = fopen(host, "rb");
    fseek(f, 0, SEEK_END); const uint32_t size = ftell(f); rewind(f);
    uint8_t* want = malloc(size); fread(want, 1, size, f); fclose(f);
    c.gpr[3] = fd; c.gpr[4] = 0; c.gpr[5] = 2; c.gpr[6] = 0x10001010; sys_fs_lseek(&c);
    check(rd32(0x10001014) == size, "size by seeking to the end");
    c.gpr[3] = fd; c.gpr[4] = 0; c.gpr[5] = 0; c.gpr[6] = 0x10001010; sys_fs_lseek(&c);
    uint32_t at = 0;                                
    while (at < size) {
        c.gpr[3] = fd; c.gpr[4] = 0x11000000 + at; c.gpr[5] = 0x40000; c.gpr[6] = 0x10001020;
        if (sys_fs_read(&c) || !rd32(0x10001024)) break;
        at += rd32(0x10001024);
    }
    check(at == size && !memcmp(vm_base + 0x11000000, want, size), "all bytes read are the file's");
    c.gpr[3] = fd; check(sys_fs_close(&c) == 0, "close");
    printf("%d failed\n", fails);
    return fails;
}
