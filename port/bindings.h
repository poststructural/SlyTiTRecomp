#pragma once
/* Which key and which controller button does what: [Keyboard] key.<action> and [Controller] pad.<action> in settings.ini
 * (docs/settings.md). No Windows calls, so port/tests/keys_test.cpp can check it. Keys are places on the keyboard, named as
 * on a US one; the names are RecompLauncher's, and our own where it has none. */
#include "cellPad.h"
#include "settings.h"
#include <cstdint>
#include <string>
#include <vector>

enum Action { A_CROSS, A_CIRCLE, A_SQUARE, A_TRIANGLE, A_L1, A_R1, A_L2, A_R2, A_L3, A_R3, A_START, A_SELECT, A_UP, A_DOWN, A_LEFT, A_RIGHT,
              A_LS_UP, A_LS_DOWN, A_LS_LEFT, A_LS_RIGHT, A_RS_UP, A_RS_DOWN, A_RS_LEFT, A_RS_RIGHT, A_WALK, ACTIONS };
struct ActionInfo { const char *name, *label, *keys, *pad; uint16_t button; };     /* the standard bindings; no button: a stick's direction */
extern const ActionInfo ACTION[ACTIONS];

/* Keys and mouse. `scan`: the place on the keyboard (0: `vk` is the same on every layout). */
struct KeyName { const char* name; int scan, vk; };
extern const KeyName KEY_NAMES[];
extern const int KEYS;
constexpr int VK_WHEEL_UP = 0x100, VK_WHEEL_DOWN = 0x101;       /* no codes of Windows' own */

/* What a controller has. The first 16 are CELL_PAD_CTRL_* bits by their number. */
enum PadInput { PAD_PS = 16, PAD_TOUCHPAD, PAD_SHARE, PAD_LS_UP, PAD_LS_DOWN, PAD_LS_LEFT, PAD_LS_RIGHT, PAD_RS_UP, PAD_RS_DOWN, PAD_RS_LEFT, PAD_RS_RIGHT, PAD_INPUTS };
extern const char* const PAD_NAMES[PAD_INPUTS];

enum Device { KEYBOARD, CONTROLLER };
constexpr int MOST = 4;                         /* inputs for one action */
typedef std::vector<int> Inputs;                /* indexes of KEY_NAMES, or PadInputs */

int input_named(Device d, const std::string& name);                     /* -1: no such; -2: kept for something else (F9) */
std::string input_name(Device d, int input);
std::string pad_shown(int input, int kind);                             /* the name on that kind of controller (CELL_PAD_HOST_*) */
std::string inputs_text(Device d, const Inputs& in);                    /* "Return|Escape", "None" */
bool inputs_parse(Device d, const std::string& text, Inputs& out);      /* false: something in it is not possible */
inline bool must_have(int action) { return action == A_CROSS || action == A_CIRCLE || action == A_START; }     /* or the menus could not be reached */
inline bool has(Device d, int action) { return d == KEYBOARD || action != A_WALK; }

struct Bindings {
    std::string path;
    Inputs in[2][ACTIONS];
    std::vector<std::string> notes;
    void standard();
    void read(const IniText& t);                                        /* a bad value counts as the default */
    void complete(IniText& t) const;                                    /* every line in the file */
    void load();                                                        /* both, on the file */
    bool set(Device d, int action, const Inputs& v);                    /* at once in the file; false: refused, nothing changed */
    int user(Device d, int input, int not_this) const;                  /* the other action that has it, or -1 */
    /* One input for an action: instead of what it has, or `add` beside it. `swap`: whoever had the input loses it, and gets what this
     * action gave up. False, and nothing changed, when an action the menus need would be left without any. */
    bool bind(Device d, int action, int input, bool add, bool swap);
    bool drop_last(Device d, int action);
    bool is_standard(Device d) const;
    bool reset(Device d);
};
extern Bindings g_bindings;                     /* changed on the game's thread only, under bindings_lock */

/* The menus always answer to these, whatever is bound: a key or button keeps the meaning it had when it went down. */
enum class Where { Play, Menu, StartScreen };
uint16_t fixed_key(int vk, Where w);            /* 0: the bindings count */
uint16_t fixed_pad(int input, Where w);
struct Latch { uint16_t as[64]{}; bool down[64]{}; };

/* The whole pad through the bindings. */
void pad_through(const Bindings& b, const CellPadHostPad& raw, CellPadHostPad& out, Where w, Latch& latch);
/* What is held far enough to be meant, for binding it. */
bool pad_input_held(const CellPadHostPad& p, int input);
