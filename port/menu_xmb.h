#pragma once
/* The game's binary XML (docs/menus.md), for adding nodes to a file as it is loaded: copies of the file's own nodes, with
 * other names, texts and places. New nodes go behind the file's end; only their parent's list of children moves there too. */
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

inline uint32_t xmb_hash(const std::string& s)
{
    uint32_t h = 0; for (char c : s) h = h * 31 + (uint8_t)(c >= 'a' && c <= 'z' ? c - 32 : c); return h;
}

struct XmbNode {
    struct Attr { uint32_t key; int type; std::string raw; };
    uint32_t tag = 0; std::vector<Attr> attrs; std::vector<XmbNode> kids;
    Attr* attr(const char* name) { const uint32_t h = xmb_hash(name); for (Attr& a : attrs) if (a.key == h) return &a; return nullptr; }
    void put(uint32_t key, int type, std::string raw)       /* sorted by hash: the game searches by halves */
    {
        size_t i = 0; while (i < attrs.size() && attrs[i].key < key) i++;
        if (i < attrs.size() && attrs[i].key == key) attrs[i] = {key, type, raw}; else attrs.insert(attrs.begin() + i, {key, type, raw});
    }
    static std::string be(uint32_t v) { return {(char)(v >> 24), (char)(v >> 16), (char)(v >> 8), (char)v}; }
    static std::string text(const std::string& s) { return be(s.empty() ? 0 : xmb_hash(s)) + s + '\0'; }
    void set(const char* name, const std::string& s) { put(xmb_hash(name), 0, text(s)); }
    void set(const char* name, int v) { put(xmb_hash(name), 1, be((uint32_t)v)); }
    void place(float x, float y)
    {
        uint32_t a, b; memcpy(&a, &x, 4); memcpy(&b, &y, 4); put(xmb_hash("position"), 4, be(a) + be(b) + be(0));
    }
    void put3(const char* name, float x, float y, float z) { std::string s; for (float f : {x, y, z}) { uint32_t v; memcpy(&v, &f, 4); s += be(v); } put(xmb_hash(name), 4, s); }
    float y() const
    {
        const uint32_t h = xmb_hash("position");
        for (const Attr& a : attrs) if (a.key == h && a.type == 4) { const uint8_t* p = (const uint8_t*)a.raw.data() + 4; const uint32_t v = p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; float f; memcpy(&f, &v, 4); return f; }
        return 0;
    }
    XmbNode* kid(const char* name) { const uint32_t h = xmb_hash(name); for (XmbNode& k : kids) if (Attr* a = k.attr("name")) if (!memcmp(a->raw.data(), be(h).data(), 4)) return &k; return nullptr; }
};

/* A file in memory: `n` bytes of it, room for `cap`. Every read is checked, and `ok` turns false when the file is not what is expected. */
struct Xmb {
    uint8_t* d; uint32_t n, cap; bool ok = true;
    Xmb(uint8_t* data, uint32_t size, uint32_t room) : d(data), n(size), cap(room) { ok = n > 0x40 && !memcmp(d, "XMLB", 4) && u16(0x10) == 1; }
    uint32_t u32(uint32_t o) { if (o > n || n - o < 4) { ok = false; return 0; } return (uint32_t)d[o] << 24 | d[o + 1] << 16 | d[o + 2] << 8 | d[o + 3]; }
    uint32_t u16(uint32_t o) { if (o > n || n - o < 2) { ok = false; return 0; } return d[o] << 8 | d[o + 1]; }
    void w32(uint32_t o, uint32_t v) { memcpy(d + o, XmbNode::be(v).data(), 4); }
    int type(uint32_t node, uint32_t i) { return u32(node + 24 + 4 * (i / 8)) >> 4 * (i % 8) & 15; }
    uint32_t named(uint32_t node, uint32_t h)               /* whether the node's name has this hash */
    {
        const uint32_t key = xmb_hash("name"), at = u32(node + 20);
        for (uint32_t i = 0, c = u16(node + 14); ok && i < c; i++) if (u32(at + 8 * i) == key) return u32(u32(at + 8 * i + 4)) == h;
        return 0;
    }
    uint32_t child(uint32_t node, uint32_t h, int deeper)   /* a child of that name; the first name may lie `deeper` levels down */
    {
        const uint32_t at = u32(node + 16), c = u16(node + 12);
        for (uint32_t i = 0; ok && i < c; i++) if (named(u32(at + 4 * i), h)) return u32(at + 4 * i);
        if (deeper) for (uint32_t i = 0; ok && i < c; i++) if (const uint32_t r = child(u32(at + 4 * i), h, deeper - 1)) return r;
        return 0;
    }
    uint32_t find(const std::string& path)                  /* "Common.3DElements.Options": its offset, or 0 */
    {
        uint32_t at = u32(0x14); int deeper = 2;
        for (size_t a = 0; ok && at && a <= path.size(); deeper = 0) {
            size_t e = path.find('.', a); if (e == std::string::npos) e = path.size();
            at = child(at, xmb_hash(path.substr(a, e - a)), deeper); a = e + 1;
        }
        return ok ? at : 0;
    }
    XmbNode copy(uint32_t node, int depth = 0)
    {
        XmbNode r; r.tag = u32(node); const uint32_t kids = u32(node + 16), at = u32(node + 20), nk = u16(node + 12), na = u16(node + 14);
        if (depth > 12) { ok = false; return r; }
        for (uint32_t i = 0; ok && i < na; i++) {
            const uint32_t key = u32(at + 8 * i), v = u32(at + 8 * i + 4); const int t = type(node, i); uint32_t len = 4;
            if (t == 4) len = 12;
            else if (t == 0) { while (v + len < n && d[v + len]) len++; len++; }
            else if (t != 1 && t != 2 && t != 5) { ok = false; break; }     /* the other kinds hold more than one value */
            if (v > n || n - v < len) { ok = false; break; }
            r.attrs.push_back({key, t, std::string((const char*)d + v, len)});
        }
        for (uint32_t i = 0; ok && i < nk; i++) r.kids.push_back(copy(u32(kids + 4 * i), depth + 1));
        return r;
    }
    uint32_t take(uint32_t bytes) { bytes = (bytes + 3) & ~3u; if (!ok || cap - n < bytes) { ok = false; return 0; } const uint32_t at = n; memset(d + at, 0, bytes); n += bytes; return at; }
    uint32_t emit(const XmbNode& x, uint32_t parent)
    {
        const uint32_t na = (uint32_t)x.attrs.size(), nk = (uint32_t)x.kids.size(), at = take(24 + 4 * ((na + 7) / 8)); if (!ok) return 0;
        w32(at, x.tag); w32(at + 8, parent); w32(at + 12, nk << 16 | na);
        for (uint32_t i = 0; i < na; i++) w32(at + 24 + 4 * (i / 8), u32(at + 24 + 4 * (i / 8)) | (uint32_t)x.attrs[i].type << 4 * (i % 8));
        const uint32_t kids = nk ? take(4 * nk) : 0, av = na ? take(8 * na) : 0; if (!ok) return 0;
        w32(at + 16, kids); w32(at + 20, av);
        for (uint32_t i = 0; i < na; i++) { const uint32_t v = take((uint32_t)x.attrs[i].raw.size()); if (!ok) return 0; memcpy(d + v, x.attrs[i].raw.data(), x.attrs[i].raw.size()); w32(av + 8 * i, x.attrs[i].key); w32(av + 8 * i + 4, v); }
        for (uint32_t i = 0; i < nk; i++) { const uint32_t k = emit(x.kids[i], at); if (!ok) return 0; w32(kids + 4 * i, k); }
        return at;
    }
    bool add(uint32_t parent, const std::vector<XmbNode>& more)     /* behind the children it has */
    {
        const uint32_t old = u32(parent + 16), c = u16(parent + 12), list = take(4 * (c + (uint32_t)more.size())); if (!ok) return false;
        if (c) memcpy(d + list, d + old, 4 * c);
        for (uint32_t i = 0; i < more.size(); i++) { const uint32_t k = emit(more[i], parent); if (!ok) return false; w32(list + 4 * (c + i), k); }
        w32(parent + 16, list); w32(parent + 12, (c + (uint32_t)more.size()) << 16 | u16(parent + 14));
        return true;
    }
};
