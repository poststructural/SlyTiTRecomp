#include "menu_pages.h"
#include "menu_xmb.h"

namespace {
enum { NONE, COMMON, FRONT_END, IN_GAME };
int which(const char* path)
{
    std::string p; for (const char* c = path; *c; c++) p += *c == '\\' ? '/' : *c >= 'A' && *c <= 'Z' ? (char)(*c + 32) : *c;
    auto ends = [&](const char* e) { const size_t n = strlen(e); return p.size() >= n && !p.compare(p.size() - n, n, e); };
    return ends("scripts/ui/common.xmb") ? COMMON : ends("scripts/ui/frontend.xmb") ? FRONT_END : ends("scripts/ui/ingame.xmb") ? IN_GAME : NONE;
}
XmbNode named(XmbNode n, const char* name, const char* text) { n.set("name", name); if (text) n.set("string", text); return n; }

/* how wide a text may be before it goes on in the next line */
void wrap(XmbNode& n, int width) { for (auto& a : n.attrs) if (a.key == 0x28C84A) { const float f = (float)width; uint32_t v; memcpy(&v, &f, 4); a.raw = XmbNode::be(a.type == 2 ? v : width); } }

/* A question: the game's Options page with a text, and the answers below it. */
bool list_page(Xmb& x, const XmbNode& options, const XmbNode& desc, std::vector<XmbNode>& out, const char* name, const char* title, const char* text, const char* const items[][2], int n)
{
    XmbNode p = named(options, name, nullptr); XmbNode *header = p.kid("Header"), *menu = p.kid("Menu"), *list = menu ? menu->kid("Menu") : nullptr;
    XmbNode* msg = header ? header->kid("Msg") : nullptr;
    if (!msg || !list || list->kids.size() < 2) return x.ok = false;
    msg->set("string", title);
    const XmbNode item = list->kids[0]; const float step = list->kids[1].y() - item.y(); list->kids.clear();
    XmbNode d = desc; XmbNode* m = d.kid("Msg"); if (!m) return x.ok = false;
    m->set("string", text); m->place(0, -20); m->put3("scale", .8f, .8f, 1);
    wrap(*m, 700);
    list->kids.push_back(*m);
    for (int i = 0; i < n; i++) { XmbNode k = named(item, items[i][0], items[i][1]); k.place(0, item.y() + (4 + i) * step); list->kids.push_back(k); }
    out.push_back(p); return true;
}

void common(Xmb& x, const bool fixed[])
{
    const uint32_t pages = x.find("Common.3DElements"), options_at = x.find("Common.3DElements.Options"), list_at = x.find("Common.3DElements.Options.Menu.Menu"),
                   game_at = x.find("Common.3DElements.Options_Game"), grey_at = x.find("Common.Elements.MenuItemDisabled");
    if (!pages || !options_at || !list_at || !game_at || !grey_at) { x.ok = false; return; }
    const XmbNode options = x.copy(options_at); XmbNode list = x.copy(list_at), page = x.copy(game_at), grey = x.copy(grey_at);
    XmbNode *header = page.kid("Header"), *names = page.kid("Data"), *values = page.kid("Menu"), *desc = page.kid("Desc");
    XmbNode *name = names ? names->kid("Subtitles") : nullptr, *value = values ? values->kid("Subtitles") : nullptr, *title = header ? header->kid("Msg") : nullptr;
    XmbNode *reset = names ? names->kid("ResetDefaults") : nullptr, *blank = values ? values->kid("Blank") : nullptr; XmbNode::Attr* colour = grey.attr("color");
    if (!x.ok || !name || !value || !title || !desc || !reset || !blank || !colour || list.kids.size() < 2) { x.ok = false; return; }

    /* Options: one more item */
    const float step = list.kids[1].y() - list.kids[0].y(); XmbNode item = named(list.kids.back(), "PC", "PC"); item.place(0, list.kids.back().y() + step);
    x.add(list_at, {item});

    std::vector<XmbNode> add;
    const XmbNode n0 = *name, v0 = *value, d0 = *desc; auto px = [](XmbNode& n) { uint32_t v = 0; if (auto* a = n.attr("position")) for (int i = 0; i < 4; i++) v = v << 8 | (uint8_t)a->raw[i]; float f; memcpy(&f, &v, 4); return f; };
    const float nx = px(*name), vx = px(*value), row = 38;       /* fourteen rows end where the description begins */
    if (XmbNode* m = desc->kid("Msg")) m->place(0, 605); else { x.ok = false; return; }      /* the plate has room below the game's place for it */
    page.set("name", "Options_PC"); title->set("string", "PC");
    const XmbNode reset0 = named(n0, "ResetDefaults", "$STR_RESET_DEFAULTS"); XmbNode r = reset0; names->kids.clear(); values->kids.clear();
    for (int i = 0; i < MENU_COUNT; i++) {
        XmbNode n = named(n0, MENU_ROWS[i].name, MENU_ROWS[i].text), v = named(v0, MENU_ROWS[i].name, "");
        if (fixed[MENU_ROWS[i].id]) { n.put(colour->key, colour->type, colour->raw); v.put(colour->key, colour->type, colour->raw); }
        n.place(nx, i * row); v.place(vx, i * row); names->kids.push_back(n); values->kids.push_back(v);
    }
    XmbNode controls = named(n0, "PcControls", "$STR_CONTROLS"); controls.place(nx, MENU_COUNT * row); names->kids.push_back(controls);
    r.place(nx, (MENU_COUNT + 1) * row); names->kids.push_back(r);
    add.push_back(page);

    page.set("name", "Options_PCKeys"); title->set("string", "$STR_CONTROLS"); names->kids.clear(); values->kids.clear();
    auto line = [&](const char* id, const char* text, float y) { XmbNode n = named(n0, id, text), v = named(v0, id, ""); n.place(nx, y); v.place(vx, y); names->kids.push_back(n); values->kids.push_back(v); };
    constexpr float key_row = 46;                           /* the plate of the game's Controls page is a low one */
    if (XmbNode* m = desc->kid("Msg")) { m->place(0, 465); wrap(*m, 1250); }
    line("PcKeysDevice", "Device", 0); line("PcKeysGroup", "Show", key_row);
    for (int i = 0; i < KEY_ROWS; i++) line(KEY_ROW_NAMES[i], "", (2 + i) * key_row);
    r = reset0; r.place(nx, (2 + KEY_ROWS) * key_row); names->kids.push_back(r);
    add.push_back(page);

    static const char* const quit[][2] = {{"No", "$STR_NO"}, {"Yes", "$STR_YES"}};
    static const char* const keep[][2] = {{"GoBack", "Go Back"}, {"Keep", "Keep"}};
    list_page(x, options, d0, add, "Options_Quit", "Quit Game", "$HUD_PROMPT_FRONTEND", quit, 2);
    list_page(x, options, d0, add, "Options_Keep", "PC", "Keep these settings?", keep, 2);
    static const char* const taken[][2] = {{"Swap", "Swap"}, {"Both", "Use for Both"}, {"Cancel", "Cancel"}};
    static const char* const reset_keys[][2] = {{"No", "$STR_NO"}, {"Yes", "$STR_YES"}};
    list_page(x, options, d0, add, "Options_PCTaken", "$STR_CONTROLS", " ", taken, 3);
    list_page(x, options, d0, add, "Options_PCKeysReset", "$STR_CONTROLS", "Put all keys, buttons and the settings on this page back to their defaults?", reset_keys, 2);
    if (x.ok) x.add(pages, add);
}

/* The item Options once more, with our name; in the title menu each item has its place, in the pause menu they line up by themselves. */
void quit_item(Xmb& x, const char* list_path, bool tracker)
{
    const uint32_t at = x.find(list_path); if (!at) { x.ok = false; return; }
    /* not the whole list: its size is of a kind that is not copied */
    const uint32_t kids = x.u32(at + 16), n = x.u16(at + 12); if (!x.ok || n < 2) { x.ok = false; return; }
    XmbNode last = x.copy(x.u32(kids + 4 * (n - 1))), before = x.copy(x.u32(kids + 4 * (n - 2))); if (!x.ok) return;
    XmbNode item = named(last, "QuitGame", "Quit Game");
    if (last.attr("position")) item.place(0, 2 * last.y() - before.y());
    if (tracker) x.add(at, {named(last, "PcTracker", "Archipelago"), item}); else x.add(at, {item});
}
}

bool menu_file(const char* path) { return which(path) != NONE; }

bool menu_add(const char* path, uint8_t* data, uint32_t n, const bool fixed[SETTINGS], bool tracker)
{
    const std::vector<uint8_t> was(data, data + n);
    memset(data + n, 0, MENU_ROOM);
    Xmb x(data, n, n + MENU_ROOM);
    if (x.ok) switch (which(path)) {
        case COMMON: common(x, fixed); break;
        case FRONT_END: quit_item(x, "FrontEnd.3DElements.MainPauseMenu.Menu.Menu", false); break;
        case IN_GAME: quit_item(x, "InGame.3DElements.Pause.Menu", tracker); break;
        default: x.ok = false;
    }
    if (!x.ok) { memcpy(data, was.data(), n); memset(data + n, 0, MENU_ROOM); return false; }
    x.w32(0xC, x.n);
    return true;
}
