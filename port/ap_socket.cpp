/* The connection to the Archipelago server: Windows' own WebSocket (WinHTTP), and its own check of the server's certificate. */
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>
#include "ap_socket.h"
#include <atomic>
#include <cstdio>
#include <deque>
#include <mutex>
#include <thread>
#ifdef _MSC_VER
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "bcrypt.lib")
#endif

namespace {
constexpr size_t LONGEST = 64u << 20;               /* a room's whole list of names is a few MB */
std::wstring wide(const std::string& s)
{
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0); std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n); return w;
}
struct Handle {
    HINTERNET h = nullptr; Handle(HINTERNET x = nullptr) : h(x) {} ~Handle() { close(); } Handle(const Handle&) = delete;
    void close() { if (h) WinHttpCloseHandle(h); h = nullptr; } operator HINTERNET() const { return h; }
    void take(HINTERNET x) { close(); h = x; }
};
struct Socket : ApSocket {
    Handle session, connection, socket; std::thread reader; std::mutex lock; std::deque<std::string> come; std::atomic<bool> open{true};
    void read()
    {
        std::string all; static thread_local char b[65536];
        for (;;) {
            DWORD got = 0; WINHTTP_WEB_SOCKET_BUFFER_TYPE type;
            if (WinHttpWebSocketReceive(socket, b, sizeof b, &got, &type) != NO_ERROR || type == WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE || all.size() + got > LONGEST) break;
            all.append(b, got);
            if (type == WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE || type == WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE) { std::lock_guard<std::mutex> g(lock); come.push_back(std::move(all)); all.clear(); }
        }
        open = false;
    }
    ~Socket() override
    {
        if (open) WinHttpWebSocketShutdown(socket, WINHTTP_WEB_SOCKET_SUCCESS_CLOSE_STATUS, nullptr, 0);
        socket.close();                             /* ends a read that waits */
        if (reader.joinable()) reader.join();
    }
    bool send(const std::string& t) override { return open && WinHttpWebSocketSend(socket, WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE, (void*)t.data(), (DWORD)t.size()) == NO_ERROR; }
    bool take(std::string& t) override { std::lock_guard<std::mutex> g(lock); if (come.empty()) return false; t = std::move(come.front()); come.pop_front(); return true; }
    bool alive() override { if (open) return true; std::lock_guard<std::mutex> g(lock); return !come.empty(); }
};
std::unique_ptr<Socket> attempt(const ApAddress& a, bool secure, DWORD& error)
{
    auto s = std::make_unique<Socket>(); error = 0;
    const auto failed = [&] { error = GetLastError(); if (!error) error = ERROR_WINHTTP_INTERNAL_ERROR; return nullptr; };
    s->session.take(WinHttpOpen(L"Sly4Recomp", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)); if (!s->session) return failed();
    WinHttpSetTimeouts(s->session, 5000, 5000, 5000, 8000);
    s->connection.take(WinHttpConnect(s->session, wide(a.host).c_str(), (INTERNET_PORT)a.port, 0)); if (!s->connection) return failed();
    Handle request(WinHttpOpenRequest(s->connection, L"GET", wide(a.path).c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, secure ? WINHTTP_FLAG_SECURE : 0)); if (!request) return failed();
    if (!WinHttpSetOption(request, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, nullptr, 0) || !WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, nullptr, 0, 0, 0) || !WinHttpReceiveResponse(request, nullptr)) return failed();
    DWORD status = 0, n = sizeof status; WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &n, WINHTTP_NO_HEADER_INDEX);
    if (status != HTTP_STATUS_SWITCH_PROTOCOLS) { error = ERROR_WINHTTP_INVALID_SERVER_RESPONSE; return nullptr; }
    DWORD never = 0; WinHttpSetOption(request, WINHTTP_OPTION_RECEIVE_TIMEOUT, &never, sizeof never);       /* a quiet room is not a lost one: the keep-alive tells */
    s->socket.take(WinHttpWebSocketCompleteUpgrade(request, 0)); if (!s->socket) return failed();
    s->reader = std::thread([p = s.get()] { p->read(); }); return s;
}
}

std::unique_ptr<ApSocket> ap_connect(const ApAddress& a, std::string& why)
{
    /* a server on this PC or the home network has no certificate; archipelago.gg always has */
    const bool near_by = a.host == "localhost" || a.host.find('.') == std::string::npos || a.host.rfind("127.", 0) == 0 || a.host.rfind("192.168.", 0) == 0 || a.host.rfind("10.", 0) == 0;
    const bool official = a.host == "archipelago.gg" || (a.host.size() > 15 && a.host.compare(a.host.size() - 15, 15, ".archipelago.gg") == 0);
    const bool first = a.how == ApAddress::Secure || (a.how == ApAddress::Either && !near_by), both = a.how == ApAddress::Either && !official;
    DWORD error, second; if (auto s = attempt(a, first, error)) return s;
    if (both && error != ERROR_WINHTTP_NAME_NOT_RESOLVED) { if (auto s = attempt(a, !first, second)) return s; }
    fprintf(stderr, "[archipelago] no connection: error %lu\n", error);
    why = error == ERROR_WINHTTP_NAME_NOT_RESOLVED ? "There is no server by that name. Check the address."
        : error == ERROR_WINHTTP_CANNOT_CONNECT || error == ERROR_WINHTTP_TIMEOUT ? "The server does not answer. Check the address and the number after the colon."
        : error == ERROR_WINHTTP_SECURE_FAILURE ? "The server's certificate is not valid." : "The server did not let the game in. Check the address and the number after the colon.";
    return nullptr;
}

/* Declared in ap_world.h; here because this is the file that knows Windows. */
void ap_sha256(const std::string& s, uint8_t out[32])
{
    memset(out, 0, 32);
    static const BCRYPT_ALG_HANDLE sha = [] { BCRYPT_ALG_HANDLE h = nullptr; BCryptOpenAlgorithmProvider(&h, BCRYPT_SHA256_ALGORITHM, nullptr, 0); return h; }();
    BCryptHash(sha, nullptr, 0, (PUCHAR)s.data(), (ULONG)s.size(), out, 32);
}
