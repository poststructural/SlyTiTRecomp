#pragma once
/* As much of JSON as Archipelago's messages need: read into values, and written back. Object members keep their order. */
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

struct Json {
    enum Kind : uint8_t { Null, Bool, Number, String, Array, Object } kind = Null;
    bool b = false; double n = 0; std::string s; std::vector<Json> a; std::vector<std::string> keys;       /* an object: keys[i] is a[i] */

    Json() = default;
    Json(bool v) : kind(Bool), b(v) {}
    Json(int v) : kind(Number), n(v) {}
    Json(int64_t v) : kind(Number), n((double)v) {}
    Json(const char* v) : kind(String), s(v) {}
    Json(std::string v) : kind(String), s(std::move(v)) {}
    static Json list() { Json j; j.kind = Array; return j; }
    static Json object(std::initializer_list<std::pair<const char*, Json>> m = {}) { Json j; j.kind = Object; for (auto& [k, v] : m) j.put(k, v); return j; }
    Json& put(const std::string& k, Json v) { keys.push_back(k); a.push_back(std::move(v)); return *this; }
    Json& add(Json v) { a.push_back(std::move(v)); return *this; }

    static const Json& none() { static const Json j; return j; }
    const Json& operator[](const char* k) const { if (kind == Object) for (size_t i = 0; i < keys.size(); i++) if (keys[i] == k) return a[i]; return none(); }
    bool has(const char* k) const { return &(*this)[k] != &none(); }
    int64_t i64(int64_t otherwise = 0) const { return kind == Number && std::fabs(n) < 9e15 ? (int64_t)n : otherwise; }
    int i32(int otherwise = 0) const { const int64_t v = i64(otherwise); return v >= INT32_MIN && v <= INT32_MAX ? (int)v : otherwise; }
    bool truth() const { return kind == Bool ? b : kind == Number && n != 0; }
    const std::string& str() const { static const std::string empty; return kind == String ? s : empty; }

    std::string text() const
    {
        std::string o; write(o); return o;
    }
    void write(std::string& o) const
    {
        switch (kind) {
            case Null: o += "null"; break;
            case Bool: o += b ? "true" : "false"; break;
            case Number: { char t[40]; if (n == std::floor(n) && std::fabs(n) < 9e15) snprintf(t, sizeof t, "%lld", (long long)n); else snprintf(t, sizeof t, "%.17g", n); o += t; break; }
            case String: quote(o, s); break;
            case Array: o += '['; for (size_t i = 0; i < a.size(); i++) { if (i) o += ','; a[i].write(o); } o += ']'; break;
            case Object: o += '{'; for (size_t i = 0; i < a.size(); i++) { if (i) o += ','; quote(o, keys[i]); o += ':'; a[i].write(o); } o += '}'; break;
        }
    }
    static void quote(std::string& o, const std::string& v)
    {
        o += '"';
        for (unsigned char c : v) { if (c == '"' || c == '\\') { o += '\\'; o += (char)c; } else if (c < 0x20) { char t[8]; snprintf(t, sizeof t, "\\u%04x", c); o += t; } else o += (char)c; }
        o += '"';
    }

    /* False, and `to` is Null, when the text is not whole and well formed. */
    static bool read(const std::string& text, Json& to)
    {
        Reader r{text.data(), text.data() + text.size()}; to = {};
        if (r.value(to, 0) && (r.blank(), r.p == r.end)) return true;
        to = {}; return false;
    }
private:
    struct Reader {
        const char *p, *end;
        void blank() { while (p < end && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) p++; }
        bool word(const char* w) { const size_t k = strlen(w); if (size_t(end - p) < k || memcmp(p, w, k)) return false; p += k; return true; }
        bool value(Json& v, int depth)
        {
            blank(); if (p >= end || depth > 64) return false;
            switch (*p) {
                case 'n': return word("null");
                case 't': v.kind = Bool; v.b = true; return word("true");
                case 'f': v.kind = Bool; return word("false");
                case '"': v.kind = String; return string(v.s);
                case '[': {
                    v.kind = Array; p++; blank(); if (p < end && *p == ']') { p++; return true; }
                    for (;;) { v.a.emplace_back(); if (!value(v.a.back(), depth + 1)) return false; blank(); if (p >= end) return false; if (*p == ',') { p++; continue; } return *p++ == ']'; }
                }
                case '{': {
                    v.kind = Object; p++; blank(); if (p < end && *p == '}') { p++; return true; }
                    for (;;) {
                        blank(); v.keys.emplace_back(); v.a.emplace_back(); if (p >= end || *p != '"' || !string(v.keys.back())) return false;
                        blank(); if (p >= end || *p++ != ':' || !value(v.a.back(), depth + 1)) return false;
                        blank(); if (p >= end) return false; if (*p == ',') { p++; continue; } return *p++ == '}';
                    }
                }
                default: {
                    char t[64]; size_t k = 0; while (p < end && k < sizeof t - 1 && (strchr("+-.eE", *p) || (*p >= '0' && *p <= '9')) && *p) t[k++] = *p++;
                    t[k] = 0; char* stop; v.kind = Number; v.n = strtod(t, &stop); return k && !*stop && std::isfinite(v.n);
                }
            }
        }
        bool hex(uint32_t& c)
        {
            c = 0; if (end - p < 4) return false;
            for (int i = 0; i < 4; i++) { const char h = *p++; const int d = h >= '0' && h <= '9' ? h - '0' : h >= 'a' && h <= 'f' ? h - 'a' + 10 : h >= 'A' && h <= 'F' ? h - 'A' + 10 : -1; if (d < 0) return false; c = c << 4 | d; }
            return true;
        }
        static void utf8(std::string& o, uint32_t c)
        {
            if (c < 0x80) o += (char)c;
            else if (c < 0x800) { o += char(0xC0 | c >> 6); o += char(0x80 | (c & 63)); }
            else if (c < 0x10000) { o += char(0xE0 | c >> 12); o += char(0x80 | (c >> 6 & 63)); o += char(0x80 | (c & 63)); }
            else { o += char(0xF0 | c >> 18); o += char(0x80 | (c >> 12 & 63)); o += char(0x80 | (c >> 6 & 63)); o += char(0x80 | (c & 63)); }
        }
        bool string(std::string& o)
        {
            for (p++; p < end; ) {
                const char c = *p++;
                if (c == '"') return true;
                if (c != '\\') { o += c; continue; }
                if (p >= end) return false;
                switch (const char e = *p++) {
                    case 'n': o += '\n'; break; case 't': o += '\t'; break; case 'r': o += '\r'; break; case 'b': o += '\b'; break; case 'f': o += '\f'; break;
                    case '"': case '\\': case '/': o += e; break;
                    case 'u': {
                        uint32_t u, low; if (!hex(u)) return false;
                        if (u >= 0xD800 && u < 0xDC00 && end - p >= 6 && p[0] == '\\' && p[1] == 'u') { const char* back = p; p += 2; if (!hex(low)) return false; if (low >= 0xDC00 && low < 0xE000) u = 0x10000 + ((u - 0xD800) << 10) + (low - 0xDC00); else p = back; }
                        utf8(o, u >= 0xD800 && u < 0xE000 ? 0xFFFD : u); break;
                    }
                    default: return false;
                }
            }
            return false;
        }
    };
};
