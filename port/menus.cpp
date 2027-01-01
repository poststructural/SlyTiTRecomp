/* The port's items in the game's menus (docs/menus.md). Three functions the game calls through a pointer are replaced:
 * reading a file (0x571FF0) and asking its size (0x572198): the three menu files get our nodes (menu_pages.cpp);
 * the menu's messages (0x48B328): what our items do; the menu's look at the pad (0x48AFE4), once a frame: the 15 s of "Keep these settings?"
 * and the wait for a save before quitting. Everything here runs on the game's own thread, except menus_frame_poll. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "menus.h"
#include "menu_pages.h"
#include "menu_xmb.h"
#include "keys.h"
#include "startup.h"
#include "background.h"
#include "archipelago.h"
#include "rsx_draw_engine.h"
#include "rsx_host_mouse.h"
#include "ppu_recomp.h"
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

extern "C" void ppu_register_function(uint64_t addr, void (*fn)(ppu_context*));
extern "C" PPU_THREAD_LOCAL void (*g_trampoline_fn)(void*);
extern "C" void ps3_indirect_call(ppu_context*);
extern "C" int ps3_savedata_hold(void);
extern "C" void ps3_host_quit(const char* why);
extern "C" int ps3_host_quitting(void);
extern "C" volatile int g_rsx_display_reload;
extern "C" int g_gcm_flip_label_late;                   /* cellGcmSys.c */
extern std::atomic<uint32_t> g_frame_vblanks;           /* main.cpp */

namespace {
typedef void (*Fn)(ppu_context*);
void run(ppu_context* ctx, Fn fn)
{
    fn(ctx);
    while (g_trampoline_fn) { const auto tail = g_trampoline_fn; g_trampoline_fn = nullptr; tail(ctx); }
}
/* A call of the game's own function from inside one of ours: below the caller's stack, and every register as before afterwards. */
constexpr uint32_t FRAME = 0x400;
uint32_t call(ppu_context* ctx, Fn fn, uint32_t a = 0, uint32_t b = 0, uint32_t c = 0)
{
    static thread_local ppu_context kept[4]; static thread_local int depth;
    if (depth >= 4) return 0;
    kept[depth] = *ctx; const uint32_t sp = (uint32_t)ctx->gpr[1] - FRAME;
    memset(vm_base + sp, 0, FRAME); vm_write64(sp, ctx->gpr[1]);
    ctx->gpr[1] = sp; ctx->gpr[3] = a; ctx->gpr[4] = b; ctx->gpr[5] = c; for (int i = 6; i <= 10; i++) ctx->gpr[i] = 0;
    depth++; run(ctx, fn); depth--;
    const uint32_t r = (uint32_t)ctx->gpr[3]; *ctx = kept[depth]; return r;
}
uint32_t call_virtual(ppu_context* ctx, uint32_t object, uint32_t slot, uint32_t arg)
{
    const uint32_t opd = vm_read32(vm_read32(object) + slot);
    static thread_local uint32_t code, toc; code = vm_read32(opd); toc = vm_read32(opd + 4);
    return call(ctx, [](ppu_context* c) { c->ctr = code; c->gpr[2] = toc; ps3_indirect_call(c); }, object, arg);
}

bool logging() { static const bool on = [] { const char* e = getenv("SLY4_MENU_LOG"); return e && *e == '1'; }(); return on; }

/* ---- the menu files ---- */
/* A file hands both questions on to another one of the same class, on the loading thread. Only the menu loader's own two calls
 * (0x4FAD4C) may see the larger size: they are told by where they return to. */
constexpr uint32_t FILE_READ = 0x571FF0, FILE_SIZE = 0x572198, LOADER_SIZE = 0x4FADD0, LOADER_READ = 0x4FAE5C;
Fn s_read, s_size;
const char* path_of(uint32_t file) { return (const char*)vm_base + file + 4; }
void file_size(ppu_context* ctx)
{
    const uint32_t file = (uint32_t)ctx->gpr[3], from = (uint32_t)ctx->lr; run(ctx, s_size);
    if (from != LOADER_SIZE || !(uint32_t)ctx->gpr[3] || !menu_file(path_of(file))) return;
    if (logging()) fprintf(stderr, "[menu] size of %s: %u\n", path_of(file), (unsigned)ctx->gpr[3]);
    ctx->gpr[3] = (uint32_t)ctx->gpr[3] + MENU_ROOM;
}
void file_read(ppu_context* ctx)
{
    const uint32_t file = (uint32_t)ctx->gpr[3], to = (uint32_t)ctx->gpr[4], want = (uint32_t)ctx->gpr[5];
    if ((uint32_t)ctx->lr != LOADER_READ || want <= MENU_ROOM || !menu_file(path_of(file))) { run(ctx, s_read); return; }
    ctx->gpr[5] = want - MENU_ROOM; run(ctx, s_read);
    if (logging()) fprintf(stderr, "[menu] read of %s: %u wanted, %u got\n", path_of(file), want, (unsigned)ctx->gpr[3]);
    if ((uint32_t)ctx->gpr[3] != want - MENU_ROOM) return;          /* a failed read stays one */
    bool fixed[SETTINGS]; for (int i = 0; i < SETTINGS; i++) fixed[i] = g_settings.fixed((SettingId)i);
    const bool ok = menu_add(path_of(file), vm_base + to, want - MENU_ROOM, fixed, archipelago_on());
    fprintf(stderr, "[menu] %s: %s\n", path_of(file), ok ? "our items added" : "not laid out as expected, left as it is");
    ctx->gpr[3] = want;
}

/* ---- pages ---- */
constexpr uint32_t MENU = 0xF65CA0, TITLE_NAMES = 0xF65CA4, PAUSE_NAMES = 0xF65E94;
constexpr uint32_t CUE_PAGE = 0x1285EC, CUE_SELECT = 0x1285FC, CUE_BACK = 0x128600, CUE_SWITCH = 0x128604;
constexpr uint32_t LAST_ITEM = 0x1285B0, GO_TO_LAST = 0x1285B8;     /* for the first and the second level of pages */
enum Page { P_PC, P_KEYS, P_QUIT, P_KEEP, P_TAKEN, P_KEYS_RESET, PAGES, P_NONE };
const char* const PAGE_NAME[PAGES] = {"Common.3DElements.Options_PC", "Common.3DElements.Options_PCKeys", "Common.3DElements.Options_Quit", "Common.3DElements.Options_Keep", "Common.3DElements.Options_PCTaken", "Common.3DElements.Options_PCKeysReset"};
uint32_t PAGE_HASH[PAGES];
const uint32_t H_OPTIONS = xmb_hash("Options"), H_PAUSE = xmb_hash("Pause"), H_TITLE = xmb_hash("MainPauseMenu"), H_PC = xmb_hash("PC"), H_QUIT = xmb_hash("QuitGame"),
               H_RESET = xmb_hash("ResetDefaults"), H_YES = xmb_hash("Yes"), H_NO = xmb_hash("No"), H_KEEP = xmb_hash("Keep"), H_BACK = xmb_hash("GoBack"),
               H_CONTROLS = xmb_hash("PcControls"), H_DEVICE = xmb_hash("PcKeysDevice"), H_GROUP = xmb_hash("PcKeysGroup"), H_SWAP = xmb_hash("Swap"), H_BOTH = xmb_hash("Both"), H_CANCEL = xmb_hash("Cancel"), H_TRACKER = xmb_hash("PcTracker");
constexpr uint32_t TEXTS = 0x4000;
uint32_t s_texts;                       /* guest memory for names and texts; asked from the game's allocator once */
Fn s_message, s_pad;

/* what the player chose and has not confirmed yet */
std::string s_wish[SETTINGS], s_before[SETTINGS]; bool s_wished, s_trying, s_asked; ULONGLONG s_try_until;
uint32_t s_quit_from, s_quit_item, s_pc_item, s_pc_row; ULONGLONG s_quit_since; bool s_quit;

uint32_t menu() { return vm_read32(MENU); }
bool title() { const uint32_t levels = vm_read32(menu() + 8); return levels && vm_read8(levels) == 0; }
uint32_t page_frame(ppu_context* ctx) { const uint32_t m = call(ctx, func_00365C24); return m ? vm_read32(m + 0x154) : 0; }
uint32_t hash_of(uint32_t frame) { return frame ? vm_read32(frame + 0x80) : 0; }
Page our(uint32_t hash) { for (int i = 0; i < PAGES; i++) if (hash == PAGE_HASH[i]) return (Page)i; return P_NONE; }

uint32_t text(const std::string& s)     /* the text in guest memory, good for the next 60 or so calls */
{
    static uint32_t next; constexpr uint32_t EACH = 128, N = TEXTS / EACH - PAGES;
    const uint32_t at = s_texts + EACH * (PAGES + next++ % N); const size_t n = s.size() < EACH - 1 ? s.size() : EACH - 1;
    memcpy(vm_base + at, s.data(), n); vm_base[at + n] = 0; return at;
}
uint32_t below(ppu_context* ctx, const std::string& name, uint32_t frame) { return frame ? call(ctx, func_004D55C4, text(name), frame) : 0; }
void show(ppu_context* ctx, uint32_t frame, const std::string& s) { if (frame) call_virtual(ctx, frame, 0xBC, text(s)); }
void sound(ppu_context* ctx, uint32_t cue)
{
    /* 0x44C494(where the handle goes, the cue, 8 zeros and more on the stack) */
    const uint32_t c = vm_read32(menu() + cue); static thread_local uint32_t s_cue; s_cue = c;
    call(ctx, [](ppu_context* x) { x->gpr[3] = x->gpr[1] + 0x200; x->gpr[4] = s_cue; func_0044C494(x); });
}
void go(ppu_context* ctx, uint32_t page) { if (title()) call(ctx, func_004665E0, menu(), 1, page); else call(ctx, func_00470770, menu(), page, 0); }

/* The game keeps the pages' names in a table by number, and the number chooses the plate behind the page. Ours borrow a number
 * while they open: PC that of Options' Game page (the wide plate), our Controls that of the game's Controls page (it opens from PC, so
 * it needs another one), the questions that of Options (the small plate). */
enum { WIDE, SMALL, WIDE_2, NUMBERS };
constexpr uint32_t NUMBER[NUMBERS][2] = {{0x10, 6}, {0xD, 5}, {0x11, 7}};   /* in the title menu, in the pause menu */
int number_of(Page p) { return p == P_PC ? WIDE : p == P_KEYS ? WIDE_2 : SMALL; }
void lend(int which, uint32_t name)
{
    static uint32_t own[2][NUMBERS]; const uint32_t at[2] = {TITLE_NAMES + 4 * NUMBER[which][0], PAUSE_NAMES + 4 * NUMBER[which][1]};
    for (int t = 0; t < 2; t++) { if (!own[t][which]) own[t][which] = vm_read32(at[t]); vm_write32(at[t], name ? name : own[t][which]); }
}
void give_back() { for (int i = 0; i < NUMBERS; i++) lend(i, 0); }
/* The plates are models. For each of a plate's states the game has a list of pairs, a page and one of its groups of text, and puts
 * the group on the model while the page is visible (0x3742E0). While a page of ours is open it stands in the list for the game's
 * page whose plate it borrows. The list is searched anew each time: it belongs to the level and goes with it. */
struct Stand { uint32_t page, group[4]; };
void swap_in_list(ppu_context* ctx, const Stand& out, const Stand& in)
{
    const uint32_t plates = call(ctx, func_00365C24), data = plates ? vm_read32(plates + 8) : 0; if (!data) return;
    const uint32_t states = vm_read32(data + 0x94), n = vm_read32(data + 0x98); if (!states || n > 256) return;
    for (uint32_t s = 0; s < n; s++) {
        const uint32_t pairs = vm_read32(states + 16 * s + 4), m = vm_read32(states + 16 * s + 8); if (!pairs || m > 64) continue;
        for (uint32_t i = 0; i < m; i++) {
            const uint32_t at = pairs + 16 * i; if (vm_read32(at + 4) != out.page) continue;
            for (int g = 0; g < 4; g++) if (out.group[g] && in.group[g] && vm_read32(at + 8) == out.group[g]) { vm_write32(at + 4, in.page); vm_write32(at + 8, in.group[g]); break; }
        }
    }
}
Stand stand(ppu_context* ctx, uint32_t page)
{
    static const char* const GROUPS[4] = {"Header", "Data", "Menu", "Desc"};
    Stand s{page, {}}; for (int i = 0; i < 4; i++) s.group[i] = below(ctx, GROUPS[i], page); return s;
}
void on_plate(ppu_context* ctx, uint32_t page, Page p)
{
    static Stand own, ours; static Page now = P_NONE;
    if (p == now && (p == P_NONE || page == ours.page)) return;
    if (now != P_NONE) swap_in_list(ctx, ours, own);
    now = p; if (p == P_NONE) return;
    ours = stand(ctx, page); own = stand(ctx, call(ctx, func_004D55C4, text(p == P_PC ? "Common.3DElements.Options_Game" : p == P_KEYS ? "Common.3DElements.Options_Controls" : "Common.3DElements.Options"), 0));
    swap_in_list(ctx, own, ours);
}
bool ready(ppu_context* ctx)
{
    if (!s_texts) {
        s_texts = call(ctx, func_0054EDB8, TEXTS, 0, 0x10); if (!s_texts) return false;
        for (int i = 0; i < PAGES; i++) strcpy((char*)vm_base + s_texts + 128 * i, PAGE_NAME[i]);
    }
    return true;
}
void open_page(ppu_context* ctx, Page p)
{
    const int which = number_of(p); lend(which, s_texts + 128 * p);
    go(ctx, NUMBER[which][!title()]);
}
void remember(int level, uint32_t frame, bool back) { vm_write32(menu() + LAST_ITEM + 4 * level, frame); vm_write32(menu() + GO_TO_LAST + 4 * level, back); }

/* ---- the PC page ---- */
int monitors()
{
    int n = 0; EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR, HDC, LPRECT, LPARAM p) -> BOOL { ++*(int*)p; return TRUE; }, (LPARAM)&n); return n ? n : 1;
}
struct Find { int want, n; RECT at; bool found; };
RECT monitor_rect(int which)            /* 0 the main one, else by the number in its device name's order */
{
    Find f{which, 0, {}, false}; RECT main{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    if (which) EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR, HDC, LPRECT r, LPARAM p) -> BOOL { Find& f = *(Find*)p; if (++f.n != f.want) return TRUE; f.at = *r; f.found = true; return FALSE; }, (LPARAM)&f);
    return f.found ? f.at : main;
}
std::vector<std::string> choices(SettingId id)
{
    std::vector<std::string> v;
    if (id == SET_MONITOR) { const int n = monitors(); v.push_back("0"); if (n > 1) for (int i = 1; i <= n && i < 10; i++) v.push_back(std::to_string(i)); }
    else if (id == SET_WINDOW_SIZE) {
        const RECT r = monitor_rect(atoi(s_wish[SET_MONITOR].c_str()));
        for (auto [w, h] : {std::pair{1280, 720}, {1600, 900}, {1920, 1080}, {2560, 1440}, {3200, 1800}, {3840, 2160}}) if (w <= r.right - r.left && h <= r.bottom - r.top) v.push_back(std::to_string(w) + "x" + std::to_string(h));
    } else for (const char* p = SETTING[id].choices; *p; ) { const size_t n = strcspn(p, "|"); v.emplace_back(p, n); p += n + (p[n] == '|'); }
    bool there = false; for (auto& s : v) there |= s == s_wish[id];
    if (!there) v.push_back(s_wish[id]);            /* a size of the player's own, from the file */
    return v;
}
std::string shown(SettingId id, const std::string& v)
{
    switch (id) {
        case SET_FPS: return v + " fps";
        case SET_MODE: return v == "borderless" ? "Borderless" : v == "windowed" ? "Window" : v;
        case SET_MONITOR: return v == "0" ? "Main" : v;
        case SET_WINDOW_SIZE: { std::string s = v; const size_t x = s.find('x'); if (x != std::string::npos) s.replace(x, 1, " x "); return s; }
        case SET_SCALE: return v == "1" ? "1x (720p)" : v == "2" ? "2x (1440p)" : v == "3" ? "3x (2160p)" : v + "x";
        case SET_ANTIALIASING: return v == "auto" ? "Auto" : v == "smaa" ? "SMAA" : v == "fxaa" ? "FXAA" : "$STR_OFF";
        case SET_BACKGROUND: return v == "mute" ? "No Sound" : v == "pause" ? "Pause" : "Keep Running";
        case SET_ARCHIPELAGO: return v == "all" ? "All Messages" : v == "mine" ? "My Messages" : v == "tracker" ? "Tracker Only" : "$STR_OFF";
        default: return v == "true" ? "$STR_ON" : v == "false" ? "$STR_OFF" : v;
    }
}
bool needs_yes(SettingId id) { return id == SET_MODE || id == SET_MONITOR || id == SET_WINDOW_SIZE || id == SET_SCALE; }
std::string description(int row)
{
    static const char* const WHAT[MENU_COUNT] = {
        "30 as on the PS3, or 60.", "A window, or the whole screen without a border.", "The display the game is on.", "The size of the window.",
        "Shows each picture in step with the display.", "A sharper picture, for a faster graphics card.",
        "Auto is the game's own at 1x, and SMAA above that.",
        "Softer shadow edges than the game's own. Counts from the next start.", "Shows the pictures a second in a corner.",
        "Leaves out the two company logos at the start.",
        "What the game does while another program is in front.",
        "$BUTTON_X Server and Name    $BUTTON_LEFT $BUTTON_RIGHT Messages"};
    if (row == MENU_COUNT) return "Keys and buttons.";
    if (row > MENU_COUNT) return "Puts this page back to its defaults.";
    const SettingId id = MENU_ROWS[row].id;
    if (g_settings.fixed(id) && id != SET_ARCHIPELAGO) return "Fixed for this session by the way the game was started.";
    if (id == SET_WINDOW_SIZE && s_wish[SET_MODE] != "windowed") return "Only for the window mode Window.";
    if (needs_yes(id) && s_wish[id] != g_settings.value[id]) return "$BUTTON_X Use this now";
    return WHAT[row];
}
int row_of(uint32_t hash) { for (int i = 0; i < MENU_COUNT; i++) if (hash == xmb_hash(MENU_ROWS[i].name)) return i; return hash == H_CONTROLS ? MENU_COUNT : hash == H_RESET ? MENU_COUNT + 1 : -1; }
void show_pc(ppu_context* ctx, uint32_t page, uint32_t focus)
{
    const uint32_t values = below(ctx, "Menu", page);
    for (const MenuRow& r : MENU_ROWS) show(ctx, below(ctx, r.name, values), shown(r.id, s_wish[r.id]));
    if (const int row = row_of(focus); row >= 0) show(ctx, below(ctx, "Desc.Msg", page), description(row));
}
void wish_is_now() { for (int i = 0; i < SETTINGS; i++) s_wish[i] = g_settings.value[i]; }

/* ---- putting a setting into effect ---- */
std::atomic<bool> s_display, s_place;
void env(const char* name, const std::string& v) { _putenv_s(name, v.c_str()); }
void window_point()
{
    const RECT r = monitor_rect(atoi(g_settings.value[SET_MONITOR].c_str()));
    if (g_settings.value[SET_MONITOR] != "0") env("RSX_WINDOW_AT", std::to_string((r.left + r.right) / 2) + "," + std::to_string((r.top + r.bottom) / 2));
}
void smoothing()
{
    const std::string m = smoothing_for(g_settings.value[SET_ANTIALIASING], g_settings.value[SET_SCALE]);
    g_rsx_smooth = m == "smaa" ? RSX_SMOOTH_SMAA : m == "fxaa" ? RSX_SMOOTH_FXAA : m == "off" ? RSX_SMOOTH_OFF : RSX_SMOOTH_TITLE;
}
void use(SettingId id)
{
    const std::string& v = g_settings.value[id];
    fprintf(stderr, "[settings] %s/%s = %s\n", SETTING[id].section, SETTING[id].key, v.c_str());
    switch (id) {
        case SET_FPS: g_gcm_flip_label_late = v == "60"; g_frame_vblanks = v == "60" ? 1 : 2; break;
        case SET_MODE: env("RSX_DISPLAY", v); s_display = true; break;
        case SET_WINDOW_SIZE: env("RSX_WINDOW", v); s_display = true; break;
        case SET_VSYNC: env("RSX_VSYNC", v == "true" ? "1" : "0"); s_display = true; break;
        case SET_SCALE: env("RSX_SCALE", v); smoothing(); s_display = true; break;
        case SET_ANTIALIASING: smoothing(); break;
        case SET_MONITOR: window_point(); s_place = true; s_display = true; break;
        case SET_FPS_COUNTER: fps_counter(v == "true"); break;
        case SET_BACKGROUND: background_mode(v); break;
        case SET_ARCHIPELAGO: archipelago_mode(v); break;
        case SET_DEADZONE: keys_apply(); break;
        default: break;                 /* the shadows and the logos count from the next start */
    }
}
void change(SettingId id, const std::string& v)
{
    if (g_settings.value[id] == v) return;
    if (!g_settings.change(id, v)) fprintf(stderr, "[settings] %s could not be written\n", g_settings.path.c_str());
    s_wish[id] = g_settings.value[id]; use(id);
}

/* The new picture first, the file only once the player has said yes. */
void try_wishes(ppu_context* ctx)
{
    for (int i = 0; i < SETTINGS; i++) {
        s_before[i] = g_settings.value[i];
        if (needs_yes((SettingId)i) && s_wish[i] != s_before[i] && !g_settings.fixed((SettingId)i)) { g_settings.value[i] = s_wish[i]; use((SettingId)i); }
    }
    s_trying = true; s_asked = false; s_try_until = GetTickCount64() + 15000;
    open_page(ctx, P_KEEP);
}
void end_try(bool keep)
{
    if (!s_trying) return;
    s_trying = false;
    for (int i = 0; i < SETTINGS; i++) {
        const std::string now = g_settings.value[i]; if (now == s_before[i] || !needs_yes((SettingId)i)) continue;
        if (keep) { if (!g_settings.change((SettingId)i, now)) fprintf(stderr, "[settings] %s could not be written\n", g_settings.path.c_str()); }
        else { g_settings.value[i] = s_before[i]; use((SettingId)i); }
    }
    fprintf(stderr, "[settings] the new picture is %s\n", keep ? "kept" : "taken back");
    wish_is_now();
}
void back_to_pc(ppu_context* ctx) { remember(1, s_pc_row, true); open_page(ctx, P_PC); }

bool pc_message(ppu_context* ctx, uint32_t type, uint32_t frame, uint32_t page)
{
    const int row = row_of(hash_of(frame));
    if (type == 6) { sound(ctx, CUE_BACK); wish_is_now(); remember(1, s_pc_item, true); give_back(); go(ctx, title() ? 0xD : 5); return true; }
    if (row < 0 || (type != 5 && type != 10 && type != 11)) return false;
    if (row == MENU_COUNT) {
        if (type == 5) { sound(ctx, CUE_SELECT); s_pc_row = frame; open_page(ctx, P_KEYS); }
        return true;
    }
    if (row == MENU_COUNT + 1) {
        if (type != 5) return true;
        sound(ctx, CUE_SELECT); bool ask = false;
        for (const MenuRow& r : MENU_ROWS) {
            const SettingId i = r.id; if (g_settings.fixed(i) || g_settings.value[i] == SETTING[i].standard) continue;
            s_wish[i] = SETTING[i].standard; if (needs_yes(i)) ask = true; else change(i, s_wish[i]);
        }
        show_pc(ctx, page, H_RESET); if (ask) { s_pc_row = frame; try_wishes(ctx); }
        return true;
    }
    const SettingId id = MENU_ROWS[row].id;
    if (type == 5 && id == SET_ARCHIPELAGO) {           /* left and right choose the messages, Cross opens the page to connect on */
        sound(ctx, CUE_SELECT); if (!archipelago_on() && !g_settings.fixed(id)) { change(id, "all"); show_pc(ctx, page, hash_of(frame)); }
        if (archipelago_on()) archipelago_page(true);
        return true;
    }
    if (g_settings.fixed(id)) return true;
    if (type == 5 && needs_yes(id)) { if (s_wish[id] == g_settings.value[id]) return true; sound(ctx, CUE_SELECT); s_pc_row = frame; try_wishes(ctx); return true; }
    const auto all = choices(id); size_t i = 0; while (all[i] != s_wish[id]) i++;
    if (all.size() < 2) return true;
    s_wish[id] = all[(i + (type == 11 ? all.size() - 1 : 1)) % all.size()];
    sound(ctx, CUE_SWITCH); if (!needs_yes(id)) change(id, s_wish[id]);
    show_pc(ctx, page, hash_of(frame)); return true;
}

/* ---- the Controls page ---- */
constexpr int K_MOTION = -1, K_DEADZONE = -2, K_NONE = -3, GROUPS_OF_KEYS = 5;
constexpr int KEY_ROW[GROUPS_OF_KEYS][KEY_ROWS] = {
    {A_CROSS, A_CIRCLE, A_SQUARE, A_TRIANGLE, A_START, A_SELECT}, {A_L1, A_R1, A_L2, A_R2, A_L3, A_R3},
    {A_LS_UP, A_LS_DOWN, A_LS_LEFT, A_LS_RIGHT, A_WALK, K_DEADZONE}, {A_RS_UP, A_RS_DOWN, A_RS_LEFT, A_RS_RIGHT, K_MOTION, K_NONE},
    {A_UP, A_DOWN, A_LEFT, A_RIGHT, K_NONE, K_NONE}};
const char* const GROUP_NAME[GROUPS_OF_KEYS] = {"Buttons", "Shoulder Buttons", "Left Stick", "Right Stick", "D-Pad"};
Device s_device = KEYBOARD; int s_group; uint32_t s_key_row;        /* what the page shows */
bool s_waiting, s_add; int s_action, s_taken_input, s_taken_by; ULONGLONG s_wait_until; std::string s_said;
constexpr ULONGLONG WAIT_KEY = 6000;

std::string input_shown(int i) { return s_device == KEYBOARD ? key_shown(i) : pad_shown(i, controller_kind()); }
std::string inputs_shown(int action)
{
    if (!has(s_device, action)) return "Keyboard Only";
    std::string s; const Inputs& in = g_bindings.in[s_device][action];
    for (size_t k = 0; k < in.size(); k++) { const std::string n = input_shown(in[k]); if (k && s.size() + n.size() > 24) { s += " ..."; break; } s += (k ? ", " : "") + n; }
    return s.empty() ? "None" : s;
}
std::string what(int action) { const std::string l = ACTION[action].label; return l; }
int key_row_of(uint32_t hash) { for (int i = 0; i < KEY_ROWS; i++) if (hash == xmb_hash(KEY_ROW_NAMES[i])) return i; return -1; }
std::string key_description(uint32_t focus)
{
    if (!s_said.empty()) return s_said;
    if (focus == H_DEVICE) return "Menus always take arrows, Return and Escape.";
    if (focus == H_GROUP) return "Which part of the controller is listed here.";
    if (focus == H_RESET) return "Puts all keys and buttons back to their defaults.";
    const int row = key_row_of(focus); if (row < 0) return "";
    const int a = KEY_ROW[s_group][row];
    if (a == K_MOTION) return g_settings.fixed(SET_MOTION) ? "Fixed for this session by the way the game was started." : "For the few scenes played by tilting the controller.";
    if (a == K_DEADZONE) return g_settings.fixed(SET_DEADZONE) ? "Fixed for this session by the way the game was started." : "How far a stick has to move before it counts.";
    if (!has(s_device, a)) return "A controller's stick walks when it is pushed half way.";
    return "$BUTTON_X Change    $BUTTON_RIGHT Add    $BUTTON_LEFT Remove";
}
void show_keys(ppu_context* ctx, uint32_t page, uint32_t focus)
{
    const uint32_t names = below(ctx, "Data", page), values = below(ctx, "Menu", page);
    show(ctx, below(ctx, "PcKeysDevice", values), s_device == KEYBOARD ? "Keyboard & Mouse" : "Controller"); show(ctx, below(ctx, "PcKeysGroup", values), GROUP_NAME[s_group]);
    for (int i = 0; i < KEY_ROWS; i++) {
        const int a = KEY_ROW[s_group][i]; std::string v; const uint32_t name = below(ctx, KEY_ROW_NAMES[i], names), value = below(ctx, KEY_ROW_NAMES[i], values);
        for (uint32_t f : {name, value}) if (f) call_virtual(ctx, f, 0x58, a != K_NONE);
        if (a == K_NONE) continue;
        if (a == K_MOTION) { const std::string& m = g_settings.value[SET_MOTION]; v = m == "auto" ? "Sensor or Right Stick" : m == "stick" ? "Right Stick" : "$STR_OFF"; }
        else if (a == K_DEADZONE) v = g_settings.value[SET_DEADZONE] + "%";
        else v = s_waiting && a == s_action ? (s_device == KEYBOARD ? "Press a key ..." : "Press a button ...") : inputs_shown(a);
        show(ctx, name, a == K_MOTION ? "Motion Control" : a == K_DEADZONE ? "Stick Dead Zone" : what(a));
        show(ctx, value, v);
    }
    if (focus) show(ctx, below(ctx, "Desc.Msg", page), key_description(focus));
}
void back_to_keys(ppu_context* ctx) { remember(1, s_key_row, true); open_page(ctx, P_KEYS); }
bool bind_now(bool swap)
{
    std::lock_guard<std::mutex> g(bindings_lock()); const bool ok = g_bindings.bind(s_device, s_action, s_taken_input, s_add, swap);
    fprintf(stderr, "[settings] %s %s = %s%s\n", s_device == KEYBOARD ? "key" : "pad", ACTION[s_action].name, inputs_text(s_device, g_bindings.in[s_device][s_action]).c_str(), ok ? "" : " (not changed)"); return ok;
}
std::string needs_one(int action) { return what(action) + " always needs at least one, or the menus could not be used."; }
bool keys_message(ppu_context* ctx, uint32_t type, uint32_t frame, uint32_t page)
{
    if (s_waiting) return type == 5 || type == 6 || type == 10 || type == 11;
    const uint32_t item = hash_of(frame);
    if (type == 6) { sound(ctx, CUE_BACK); s_said.clear(); back_to_pc(ctx); return true; }
    if (type != 5 && type != 10 && type != 11) return false;
    const int turn = type == 11 ? -1 : 1; s_said.clear();
    if (item == H_DEVICE) { s_device = s_device == KEYBOARD ? CONTROLLER : KEYBOARD; sound(ctx, CUE_SWITCH); }
    else if (item == H_GROUP) { s_group = (s_group + turn + GROUPS_OF_KEYS) % GROUPS_OF_KEYS; sound(ctx, CUE_SWITCH); }
    else if (item == H_RESET) { if (type == 5) { sound(ctx, CUE_SELECT); s_key_row = frame; open_page(ctx, P_KEYS_RESET); } return true; }
    else if (const int row = key_row_of(item); row >= 0) {
        const int a = KEY_ROW[s_group][row];
        if (a == K_NONE) return true;
        if (a < 0) {
            const SettingId id = a == K_MOTION ? SET_MOTION : SET_DEADZONE; if (g_settings.fixed(id)) return true;
            static const std::vector<std::string> MOTIONS = {"auto", "stick", "off"}, ZONES = {"0", "4", "8", "12", "16", "20", "25", "30", "35", "40"};
            const auto& all = a == K_MOTION ? MOTIONS : ZONES; const std::string now = g_settings.value[id]; size_t i = 0;
            if (a == K_MOTION) { while (i < all.size() - 1 && all[i] != now) i++; i = (i + all.size() + turn) % all.size(); }
            else {      /* a value of the player's own between two of ours goes to the next one */
                const int n = atoi(now.c_str());
                if (turn > 0) { while (i < all.size() && atoi(all[i].c_str()) <= n) i++; i %= all.size(); }
                else { i = all.size(); while (i > 0 && atoi(all[i - 1].c_str()) >= n) i--; i = i ? i - 1 : all.size() - 1; }
            }
            sound(ctx, CUE_SWITCH); change(id, all[i]);
        } else if (!has(s_device, a)) return true;
        else if (type == 11) {
            bool ok; { std::lock_guard<std::mutex> g(bindings_lock()); ok = g_bindings.drop_last(s_device, a); }
            sound(ctx, ok ? CUE_SWITCH : CUE_BACK); if (!ok && must_have(a)) s_said = needs_one(a);
        } else if (type == 10 && g_bindings.in[s_device][a].size() >= MOST) { sound(ctx, CUE_BACK); s_said = "Four is the most for one."; }
        else {
            sound(ctx, CUE_SELECT); s_action = a; s_add = type == 10; s_key_row = frame; s_waiting = true; s_wait_until = GetTickCount64() + WAIT_KEY; bind_listen(s_device);
            s_said = "Press the " + std::string(s_device == KEYBOARD ? "key or mouse button" : "button") + " for " + what(a);
        }
    }
    show_keys(ctx, page, item); return true;
}
/* once a frame while the page waits for a key */
void wait_for_key(ppu_context* ctx, uint32_t page, bool here)
{
    bool cancelled; const int i = bind_heard(&cancelled); const bool late = GetTickCount64() >= s_wait_until;
    if (i < 0 && !cancelled && !late && here) return;
    bind_stop(); s_waiting = false; s_said.clear(); if (!here) return;
    if (i < 0) { sound(ctx, CUE_BACK); show_keys(ctx, page, hash_of(s_key_row)); return; }
    s_taken_input = i; s_taken_by = g_bindings.user(s_device, i, s_action);
    if (s_taken_by >= 0) { sound(ctx, CUE_PAGE); open_page(ctx, P_TAKEN); return; }
    sound(ctx, CUE_SELECT); bind_now(false); show_keys(ctx, page, hash_of(s_key_row));
}
std::string taken_question() { return input_shown(s_taken_input) + " is already used for " + what(s_taken_by) + ". You chose it for " + what(s_action) + "."; }
void show_taken(ppu_context* ctx, uint32_t page) { show(ctx, below(ctx, "Menu.Menu.Msg", page), taken_question()); show(ctx, below(ctx, "Menu.Menu.Swap", page), s_add ? "Move It Here" : "Swap"); }
bool taken_message(ppu_context* ctx, uint32_t type, uint32_t item, uint32_t page)
{
    if (type == 6 || (type == 5 && item == H_CANCEL)) { sound(ctx, CUE_BACK); back_to_keys(ctx); return true; }
    if (type != 5 || (item != H_SWAP && item != H_BOTH)) return false;
    if (bind_now(item == H_SWAP)) { sound(ctx, CUE_SELECT); back_to_keys(ctx); }
    else { sound(ctx, CUE_BACK); show(ctx, below(ctx, "Menu.Menu.Msg", page), needs_one(s_taken_by)); }
    return true;
}
void reset_keys()
{
    { std::lock_guard<std::mutex> g(bindings_lock()); g_bindings.reset(KEYBOARD); g_bindings.reset(CONTROLLER); }
    for (SettingId id : {SET_MOTION, SET_DEADZONE}) if (!g_settings.fixed(id)) change(id, SETTING[id].standard);
    fprintf(stderr, "[settings] keys and buttons: the defaults\n");
}

bool message(ppu_context* ctx, uint32_t type, uint32_t frame)
{
    if (!menu() || !ready(ctx)) return false;
    const uint32_t page = page_frame(ctx), h = hash_of(page), item = hash_of(frame);
    if (s_quit) return type == 5 || type == 6 || type == 9 || type == 10 || type == 11;      /* on the way out */
    if (archipelago_page_open()) return type == 5 || type == 6 || type == 9 || type == 10 || type == 11;     /* it takes the keys itself */
    if (archipelago_tracker_open()) {       /* it covers the pause menu */
        if (type == 6) { sound(ctx, CUE_BACK); archipelago_tracker(false); }
        if (type == 5 || type == 10 || type == 11) { sound(ctx, CUE_SWITCH); archipelago_turn(type == 11 ? -1 : 1); }
        return type == 5 || type == 6 || type == 10 || type == 11;
    }
    switch (our(h)) {
        case P_PC: return pc_message(ctx, type, frame, page);
        case P_KEYS: return keys_message(ctx, type, frame, page);
        case P_TAKEN: return taken_message(ctx, type, item, page);
        case P_KEYS_RESET:
            if (type != 6 && !(type == 5 && (item == H_YES || item == H_NO))) return false;
            sound(ctx, type == 5 && item == H_YES ? CUE_SELECT : CUE_BACK); if (type == 5 && item == H_YES) reset_keys();
            back_to_keys(ctx); return true;
        case P_QUIT:
            if (type == 6 || (type == 5 && item == H_NO)) { sound(ctx, CUE_BACK); remember(0, s_quit_item, true); give_back(); go(ctx, s_quit_from); return true; }
            if (type == 5 && item == H_YES) { sound(ctx, CUE_SELECT); s_quit = true; s_quit_since = GetTickCount64(); fprintf(stderr, "[menu] quit chosen\n"); return true; }
            return false;
        case P_KEEP:
            if (type == 6 || (type == 5 && (item == H_KEEP || item == H_BACK))) { const bool keep = type == 5 && item == H_KEEP; sound(ctx, keep ? CUE_SELECT : CUE_BACK); end_try(keep); back_to_pc(ctx); return true; }
            return false;
        default: break;
    }
    if (type != 5 || !frame) return false;
    if (h == H_OPTIONS) {
        if (item != H_PC) { give_back(); return false; }
        sound(ctx, CUE_SELECT); sound(ctx, CUE_PAGE); wish_is_now(); s_pc_item = frame; remember(1, frame, false); open_page(ctx, P_PC); return true;
    }
    if ((h == H_PAUSE || h == H_TITLE) && item == H_OPTIONS) give_back();
    if (h == H_PAUSE && item == H_TRACKER) { sound(ctx, CUE_SELECT); if (archipelago_on()) { if (archipelago_connected()) archipelago_tracker(true); else archipelago_page(true); } return true; }
    if ((h == H_PAUSE || h == H_TITLE) && item == H_QUIT) {
        s_quit_from = title() ? vm_read8(vm_read32(menu() + 8) + 1) : vm_read8(menu() + 0x1F);
        sound(ctx, CUE_SELECT); sound(ctx, CUE_PAGE); s_quit_item = frame; remember(0, frame, false); open_page(ctx, P_QUIT); return true;
    }
    return false;
}
void after(ppu_context* ctx, uint32_t type, uint32_t frame)
{
    if (!s_texts || (type != 1 && type != 12 && type != 16)) return;
    const uint32_t page = page_frame(ctx);
    const Page p = our(hash_of(page));
    if (p == P_PC) show_pc(ctx, page, type == 1 ? hash_of(frame) : 0);
    if (p == P_KEYS) { if (type == 1 && !s_waiting) s_said.clear(); show_keys(ctx, page, type == 1 ? hash_of(frame) : 0); }
    if (p == P_TAKEN && type != 1) show_taken(ctx, page);
}

void menu_message(ppu_context* ctx)
{
    const uint32_t m = (uint32_t)ctx->gpr[3], type = vm_read32(m), frame = vm_read32(m + 0xC);
    if (logging()) fprintf(stderr, "[menu] message %u item %08X page %08X level %d,%d state %u\n", type, hash_of(frame), hash_of(page_frame(ctx)), (int)(int8_t)vm_read8(vm_read32(menu() + 8)), (int)(int8_t)vm_read8(vm_read32(menu() + 8) + 1), vm_read8(menu() + 0x1F));
    if (message(ctx, type, frame)) { ctx->gpr[3] = 1; return; }
    run(ctx, s_message); after(ctx, type, frame);
}

/* What the keys with a fixed meaning in the menus mean now. */
Where where()
{
    const uint32_t at = vm_read32(menu() + 8); if (!at) return Where::Play;
    if (vm_read8(at) == 0) return vm_read8(at + 1) == 7 ? Where::StartScreen : Where::Menu;
    /* in a level: +0x1F is 0 in play, 3 at a yes/no question, 4 and up on the pause menu's pages; the level's state 10 is "Job Failed!" */
    return vm_read8(menu() + 0x1F) || vm_read8(at + 1) == 10 ? Where::Menu : Where::Play;
}
/* Once a frame on the game's thread, whether a page is open or not. */
void each_frame(ppu_context* ctx)
{
    keys_where(where());
    if (!s_texts) return;
    const uint32_t page = page_frame(ctx); const Page p = our(hash_of(page)); on_plate(ctx, page, p);
    if (archipelago_tracker_open() && hash_of(page) != H_PAUSE) archipelago_tracker(false);      /* the menu closed under it */
    if (archipelago_page_open() && hash_of(page) != H_PAUSE && p != P_PC) archipelago_page(false);
    if (s_waiting) wait_for_key(ctx, page, p == P_KEYS);
    if (!s_trying && !s_quit) return; const ULONGLONG now = GetTickCount64();
    static ULONGLONG said;
    if (s_trying) {
        if (p == P_KEEP) s_asked = true;     /* the question is on screen; new for each trial */
        if (now >= s_try_until || (s_asked && p != P_KEEP)) { const bool here = p == P_KEEP; end_try(false); if (here) back_to_pc(ctx); return; }
        const ULONGLONG left = (s_try_until - now + 999) / 1000;
        if (p == P_KEEP && left != said) { said = left; show(ctx, below(ctx, "Menu.Menu.Msg", page), "Keep these settings? Going back in " + std::to_string(left) + (left == 1 ? " second." : " seconds.")); }
    }
    if (s_quit && !ps3_host_quitting()) {
        if (ps3_savedata_hold()) { ps3_host_quit("Quit Game"); return; }
        const ULONGLONG waited = now - s_quit_since;
        if (waited > 60000) { s_quit = false; said = 0; fprintf(stderr, "[menu] a save has not finished in 60 s: the game stays open\n"); show(ctx, below(ctx, "Menu.Menu.Msg", page), "The save has not finished. The game stays open."); }
        else if (said != 1000) { said = 1000; show(ctx, below(ctx, "Menu.Menu.Msg", page), "Waiting for the save to finish."); }
    }
}
/* SLY4_MENU_LOG: the title's and pause menu's three state numbers as they change, with the time. */
void log_states()
{
    static uint32_t last = ~0u; const uint32_t at = vm_read32(menu() + 8); if (!at) return;
    const uint32_t now = vm_read32(at); if (now == last) return;
    last = now; fprintf(stderr, "[menu] states %d,%d,%d at %llu ms\n", (int8_t)(now >> 24), (int8_t)(now >> 16), (int8_t)(now >> 8), (unsigned long long)GetTickCount64());
}
/* General/skip_logos. The title's start is a row of states (0x491730): 5 shows two cards, the health warning and "Sony Computer
 * Entertainment presents", with the number of the card at +0x1064 and step 5 at the end of each; 6 plays Movies/SanzaruSplash.bik; 7 is the title.
 * After the first card we ask for what follows the last one (5, 2). The film is marked as ended (+0x114) as soon as it is open: the game
 * then does all it does after the film, such as giving the edge smoothing its memory back (0x46619C) and the fade to the title. */
Fn s_state;
void skip_logos(ppu_context* ctx)
{
    const uint32_t m = menu(), at = vm_read32(m + 8); if (!at || !title() || !s_state) return;
    const uint8_t *s = vm_base + at;
    if (s[1] == 5 && s[2] == 1 && s[3] == 5 && vm_read32(m + 0x1064) == 0) { fprintf(stderr, "[menu] logo card left out\n"); call(ctx, s_state, m, 2, 2); }
    else if (s[1] == 6 && s[2] == 1) {
        const uint32_t film = vm_read32(vm_read32(m + 0x14) + vm_read16(m + 6));
        if (film && !vm_read32(film + 0x114)) { fprintf(stderr, "[menu] logo film left out\n"); vm_write32(film + 0x114, 1); }
    }
}
void menu_pad(ppu_context* ctx) { if (!(uint32_t)ctx->gpr[3] && menu()) { if (logging()) log_states(); if (g_settings.on(SET_SKIP_LOGOS)) skip_logos(ctx); each_frame(ctx); } run(ctx, s_pad); }
}

void menus_install()
{
    for (int i = 0; i < PAGES; i++) PAGE_HASH[i] = xmb_hash(strrchr(PAGE_NAME[i], '.') + 1);
    for (uint64_t i = 0; i < function_table_count; i++) {
        const uint32_t a = (uint32_t)function_table[i].addr; const Fn f = function_table[i].func;
        if (a == FILE_READ) s_read = f;
        if (a == FILE_SIZE) s_size = f;
        if (a == 0x48B328) s_message = f;
        if (a == 0x48AFE4) s_pad = f;
        if (a == 0x4665E0) s_state = f;
    }
    const char* off = getenv("SLY4_MENU"); const bool all = s_read && s_size && s_message && s_pad && !(off && *off == '0');
    fprintf(stderr, "[menu] settings and Quit Game in the menus: %s\n", all ? "on" : "off");
    if (!all) return;
    ppu_register_function(FILE_READ, file_read); ppu_register_function(FILE_SIZE, file_size);
    ppu_register_function(0x48B328, menu_message); ppu_register_function(0x48AFE4, menu_pad);
}

/* Closing the window follows the same rule as Quit Game: not while a save is being written. The game goes on meanwhile. */
static ULONGLONG s_close_since;
static int may_close()
{
    if (ps3_savedata_hold()) return 1;
    if (!s_close_since) { s_close_since = GetTickCount64(); fprintf(stderr, "[menu] the window closes when the save is written\n"); }
    return 0;
}

void menus_start()
{
    if (!g_settings.fixed(SET_MONITOR)) window_point();
    if (g_settings.on(SET_FPS_COUNTER)) fps_counter(true);
    background_mode(g_settings.value[SET_BACKGROUND]);
    archipelago_mode(g_settings.value[SET_ARCHIPELAGO]);
    const size_t end = g_settings.path.find_last_of("\\/"); ap_link_start(end == std::string::npos ? "." : g_settings.path.substr(0, end));
    rsx_host_window_close_ask(may_close);
}

static HWND game_window()
{
    HWND w = nullptr; EnumThreadWindows(GetCurrentThreadId(), [](HWND h, LPARAM p) -> BOOL { if (!IsWindowVisible(h)) return TRUE; *(HWND*)p = h; return FALSE; }, (LPARAM)&w); return w;
}
bool menus_closing() { return s_close_since != 0; }
void menus_frame_poll()
{
    if (archipelago_page_open()) ap_page_window(game_window());
    if (s_close_since) {
        const HWND w = game_window();
        if (ps3_savedata_hold()) { s_close_since = 0; if (w) PostMessageA(w, WM_CLOSE, 0, 0); }
        else if (GetTickCount64() - s_close_since > 60000) {
            s_close_since = 0; fprintf(stderr, "[menu] a save has not finished in 60 s: the window stays open\n");
            if (w) SetWindowTextA(w, "The save has not finished: the game stays open");
        }
    }
    if (s_place.exchange(false)) {      /* the window to the middle of its display; the engine lays its mode out for the display it finds it on */
        const HWND w = game_window();
        const RECT to = monitor_rect(atoi(g_settings.value[SET_MONITOR].c_str())); RECT r;
        if (w && GetWindowRect(w, &r)) SetWindowPos(w, nullptr, (to.left + to.right - (r.right - r.left)) / 2, (to.top + to.bottom - (r.bottom - r.top)) / 2, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    if (s_display.exchange(false)) g_rsx_display_reload = 1;
}
