#include "ap_form.h"
#include <algorithm>

std::u32string ap_utf32(const std::string& s)
{
    std::u32string o;
    for (size_t i = 0; i < s.size(); ) {
        const unsigned char c = s[i++]; int more = c < 0x80 ? 0 : c >> 5 == 6 ? 1 : c >> 4 == 14 ? 2 : c >> 3 == 30 ? 3 : -1;
        char32_t v = more <= 0 ? c : c & (0x3F >> more); bool ok = more >= 0;
        for (; ok && more; more--) { if (i < s.size() && (s[i] & 0xC0) == 0x80) v = v << 6 | (s[i++] & 0x3F); else ok = false; }
        o += ok ? v : U'\xFFFD';
    }
    return o;
}
std::string ap_utf8(const std::u32string& s)
{
    std::string o;
    for (char32_t c : s) {
        if (c < 0x80) o += (char)c;
        else if (c < 0x800) { o += char(0xC0 | c >> 6); o += char(0x80 | (c & 63)); }
        else if (c < 0x10000) { o += char(0xE0 | c >> 12); o += char(0x80 | (c >> 6 & 63)); o += char(0x80 | (c & 63)); }
        else { o += char(0xF0 | c >> 18); o += char(0x80 | (c >> 12 & 63)); o += char(0x80 | (c >> 6 & 63)); o += char(0x80 | (c & 63)); }
    }
    return o;
}
namespace {
constexpr const char32_t* LETTERS[2][4] = {{U"1234567890", U"qwertyuiop", U"asdfghjkl:", U"zxcvbnm.-_"}, {U"!@#$%&*()+", U"QWERTYUIOP", U"ASDFGHJKL;", U"ZXCVBNM,/?"}};
constexpr const char32_t* LAST[4] = {U"Shift", U"Space", U"Delete", U"Done"};
std::string trimmed(std::string s) { while (!s.empty() && s.back() == ' ') s.pop_back(); return s.substr(std::min(s.find_first_not_of(' '), s.size())); }
}

void ApForm::open(const ApLogin& l, bool is_linked)
{
    field[SERVER] = ap_utf32(l.server); field[NAME] = ap_utf32(l.name); field[PASSWORD] = ap_utf32(l.password); hide = l.hide; linked = is_linked;
    letters = shift = false; go(linked ? CONNECT : !l.server.empty() && l.server.back() != ':' ? l.name.empty() ? NAME : CONNECT : SERVER);
}
ApLogin ApForm::login() const { return {trimmed(ap_utf8(field[SERVER])), trimmed(ap_utf8(field[NAME])), ap_utf8(field[PASSWORD]), hide}; }
void ApForm::go(int to) { row = (to + ROWS) % ROWS; mark = row < FIELDS ? field[row].size() : 0; version++; }

void ApForm::type(char32_t c)
{
    if (row >= FIELDS || c < 0x20 || c == 0x7F || linked) return;
    auto& f = field[row]; if (f.size() >= LONGEST[row]) return;
    f.insert(f.begin() + mark++, c); version++;
}
ApAsk ApForm::key(ApKey k, bool controller)
{
    version++;
    if (letters) { if (controller) return letter_key(k); letters = false; }
    const bool typing = row < FIELDS && !linked;
    switch (k) {
        case ApKey::Up: go(row - 1); break;
        case ApKey::Down: go(row + 1); break;
        case ApKey::Left: if (typing && mark) mark--; break;
        case ApKey::Right: if (typing && mark < field[row].size()) mark++; break;
        case ApKey::Home: if (typing) mark = 0; break;
        case ApKey::End: if (typing) mark = field[row].size(); break;
        case ApKey::Delete: if (typing && mark) field[row].erase(--mark, 1); break;
        case ApKey::DeleteAfter: if (typing && mark < field[row].size()) field[row].erase(mark, 1); break;
        case ApKey::Shift: break;
        case ApKey::Back: return ApAsk::Close;
        case ApKey::Accept:
            if (row < FIELDS) { if (controller && !linked) { letters = true; shift = false; at_x = 0; at_y = 1; } else go(row == PASSWORD ? CONNECT : row + 1); }
            else if (row == HIDE) hide = !hide;
            else return row == CLOSE ? ApAsk::Close : linked ? ApAsk::Disconnect : ApAsk::Connect;
            break;
    }
    return ApAsk::Nothing;
}
ApAsk ApForm::letter_key(ApKey k)
{
    const int columns = at_y == LETTER_ROWS - 1 ? 4 : LETTER_COLUMNS;
    const auto line = [&](int to) {         /* the last line has four wide keys under the ten */
        to = (to + LETTER_ROWS) % LETTER_ROWS; const bool was = at_y == LETTER_ROWS - 1, is = to == LETTER_ROWS - 1;
        if (!was && is) at_x = at_x * 4 / LETTER_COLUMNS; else if (was && !is) at_x = at_x * LETTER_COLUMNS / 4 + 1;
        at_y = to;
    };
    switch (k) {
        case ApKey::Up: line(at_y - 1); break;
        case ApKey::Down: line(at_y + 1); break;
        case ApKey::Left: at_x = (at_x + columns - 1) % columns; break;
        case ApKey::Right: at_x = (at_x + 1) % columns; break;
        case ApKey::Shift: shift = !shift; break;
        case ApKey::Delete: if (mark) field[row].erase(--mark, 1); break;
        case ApKey::Back: letters = false; break;
        case ApKey::Accept:
            if (at_y < LETTER_ROWS - 1) type(LETTERS[shift][at_y][at_x]);
            else if (at_x == 0) shift = !shift;
            else if (at_x == 1) type(U' ');
            else if (at_x == 2) { if (mark) field[row].erase(--mark, 1); }
            else { letters = false; go(row == PASSWORD ? CONNECT : row + 1); }
            break;
        default: break;
    }
    return ApAsk::Nothing;
}
std::u32string ApForm::shown(int f) const { return f == PASSWORD || (f == SERVER && hide) ? std::u32string(field[f].size(), U'\x2022') : field[f]; }
std::u32string ApForm::letter(int x, int y) const { return y < LETTER_ROWS - 1 ? std::u32string(1, LETTERS[shift][y][x]) : LAST[x]; }
