#pragma once
/* A WebSocket to an Archipelago server. ap_socket.cpp makes one with what Windows brings (WinHTTP), so the port needs no library for it. */
#include <memory>
#include <string>
struct ApSocket {
    virtual ~ApSocket() = default;
    virtual bool send(const std::string& text) = 0;
    virtual bool take(std::string& text) = 0;       /* the next whole message that has come; false: none yet */
    virtual bool alive() = 0;                       /* false once it has closed and every message is taken */
};
struct ApAddress { std::string host; int port = 38281; enum { Either, Plain, Secure } how = Either; std::string path = "/", name, password; };
bool ap_address(std::string text, ApAddress& to);   /* host, host:port, ws(s)://host:port, archipelago://name:password@host:port */
/* Waits for the answer, up to some 10 s. Null, and why in plain words. */
std::unique_ptr<ApSocket> ap_connect(const ApAddress& a, std::string& why);
