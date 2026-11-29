// SPDX-FileCopyrightText: Copyright 2026 bbport contributors
// SPDX-License-Identifier: GPL-2.0-or-later
// shlink-probe: the server link without the game. Signs in through the link as the game does
// (np_handler.cpp with BB_SHADNET_LINK=1), then connects to the Rpc bridge and reads the first
// packet shadNet sends on its TCP side (ServerInfo, its protocol version): it comes only when the
// cookie, the handshake, the welcome and the Rpc tunnel all work.
//
//   shlink-probe <host> <link port> <online id> <secret> [server key] [build]
//
// With BB_SHADNET_PARTY (the party's "<name>:<secret>") and SHLINK_PROBE_PEER (another probe's
// online id, in the same party) it then joins the party and sends the other probe Data frames at
// its virtual address until one of the other's comes back: the peers' path through the server.

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <thread>

#include <atomic>
#include <mutex>

#include <arpa/inet.h>
#include <netdb.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include "common/logging/log.h"
#include "net_link.h"
#include "server_link.h"

namespace Net = Libraries::Net;

namespace {

void Observe(std::string_view event, std::string_view detail) {
    std::printf("link: %.*s %.*s\n", int(event.size()), event.data(), int(detail.size()),
                detail.data());
    std::fflush(stdout);
}

std::mutex g_data_mutex;
std::string g_data_text;
std::atomic<u32> g_data_from{0};

void OnData(u32 addr_nbo, u16, const u8* frame, u32 len) {
    std::lock_guard lock(g_data_mutex);
    if (g_data_text.empty()) {
        g_data_text.assign(reinterpret_cast<const char*>(frame), len);
        g_data_from.store(addr_nbo);
    }
}

// The party and the Data frames (see the top): 0 when one of the peer's frames came.
int DataProbe(const char* self, const char* peer) {
    const auto joined_until = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    while (!Net::ServerLinkPartyJoined() && std::chrono::steady_clock::now() < joined_until) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    if (!Net::ServerLinkPartyJoined()) {
        std::printf("RESULT data: not in the party in 15 s\n");
        return 1;
    }
    const auto at = Net::Link::VirtualAddressOf(peer);
    std::printf("in the party; the peer %s is at %u.%u.%u.%u:%u\n", peer, at.ipv4 >> 24,
                (at.ipv4 >> 16) & 0xFF, (at.ipv4 >> 8) & 0xFF, at.ipv4 & 0xFF, at.port);
    const std::string text = std::string{"shlink-probe from "} + self;
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    // Some frames on after the first came: the peer may still be waiting for one of ours.
    int after = -1;
    while (std::chrono::steady_clock::now() < until && after != 0) {
        Net::ServerLinkSendData(htonl(at.ipv4), htons(at.port), text.data(),
                                static_cast<u32>(text.size()));
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        std::lock_guard lock(g_data_mutex);
        if (!g_data_text.empty()) {
            after = after < 0 ? 10 : after - 1;
        }
    }
    std::lock_guard lock(g_data_mutex);
    if (g_data_text.empty()) {
        std::printf("RESULT data: nothing from the peer in 20 s\n");
        return 1;
    }
    const u32 from = ntohl(g_data_from.load());
    const bool right = from == at.ipv4;
    std::printf("RESULT data %s: \"%s\" from %u.%u.%u.%u\n", right ? "ok" : "from another address",
                g_data_text.c_str(), from >> 24, (from >> 16) & 0xFF, (from >> 8) & 0xFF,
                from & 0xFF);
    return right ? 0 : 1;
}

bool ReadAll(int sock, unsigned char* out, size_t size) {
    size_t got = 0;
    while (got < size) {
        const ssize_t n = recv(sock, out + got, size - got, 0);
        if (n <= 0) {
            return false;
        }
        got += static_cast<size_t>(n);
    }
    return true;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 5) {
        std::fprintf(stderr, "usage: %s <host> <link port> <online id> <secret> [key] [build]\n",
                     argv[0]);
        return 2;
    }
    addrinfo hints{};
    hints.ai_family = AF_INET;
    addrinfo* found = nullptr;
    if (getaddrinfo(argv[1], nullptr, &hints, &found) != 0 || !found) {
        std::fprintf(stderr, "%s does not resolve\n", argv[1]);
        return 2;
    }
    const u32 addr = reinterpret_cast<sockaddr_in*>(found->ai_addr)->sin_addr.s_addr;
    freeaddrinfo(found);
    const u16 port = static_cast<u16>(std::atoi(argv[2]));

    Net::SetServerLinkObserver(Observe);
    Net::SetServerLinkDataSink(OnData);
    Net::SetServerLinkBuild(argc > 6 ? argv[6] : "bb-build 1;version=bbport-linux;protocol=0");
    Net::ConfigureServerLink(addr, htons(port), argv[3], argv[4], argc > 5 ? argv[5] : "");

    // The welcome (a new account's work can take a few seconds) or the refusal.
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    while (!Net::ServerLinkWelcomed() && Net::ServerLinkRefusal().empty() &&
           std::chrono::steady_clock::now() < until) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    if (!Net::ServerLinkRefusal().empty()) {
        std::printf("RESULT refused: %s\n", Net::ServerLinkRefusal().c_str());
        return 1;
    }
    if (!Net::ServerLinkWelcomed()) {
        std::printf("RESULT no welcome in 30 s\n");
        return 1;
    }
    std::printf("welcomed%s%s\n", Net::ServerLinkWarning().empty() ? "" : ", warned: ",
                Net::ServerLinkWarning().c_str());

    const u16 bridge = Net::StartRpcBridge();
    const int sock = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    to.sin_port = htons(bridge);
    timeval timeout{10, 0};
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    if (bridge == 0 || connect(sock, reinterpret_cast<sockaddr*>(&to), sizeof(to)) != 0) {
        std::printf("RESULT no Rpc bridge\n");
        return 1;
    }
    // shadNet's header (shadnet/client.h): type u8, command u16, size u32 (with the header),
    // packet id u64; ServerInfo's payload starts with the protocol version (u32).
    unsigned char header[15];
    if (!ReadAll(sock, header, sizeof(header))) {
        std::printf("RESULT nothing from shadNet through the tunnel\n");
        return 1;
    }
    u32 size = 0;
    std::memcpy(&size, header + 3, sizeof(size));
    unsigned char payload[64]{};
    const size_t want = size > 15 ? std::min<size_t>(size - 15, sizeof(payload)) : 0;
    if (!ReadAll(sock, payload, want)) {
        std::printf("RESULT ServerInfo cut short\n");
        return 1;
    }
    u32 version = 0;
    std::memcpy(&version, payload, sizeof(version));
    std::printf("RESULT ok: packet type %u (3: ServerInfo), shadNet protocol %u\n", header[0],
                version);
    if (header[0] != 3) {
        close(sock);
        return 1;
    }
    const char* peer = std::getenv("SHLINK_PROBE_PEER");
    const int data = peer != nullptr && *peer != '\0' ? DataProbe(argv[3], peer) : 0;
    close(sock);
    return data;
}

// The GPU library's log (common/logging/log.h), for the link's lines without the GPU library.
namespace Common::Log {
bool ShouldLog(Level level) {
    return level >= Level::info;
}
void Write(std::string_view log_class, Level, const char*, int, std::string&& message) {
    std::printf("%.*s: %s\n", int(log_class.size()), log_class.data(), message.c_str());
    std::fflush(stdout);
}
} // namespace Common::Log
