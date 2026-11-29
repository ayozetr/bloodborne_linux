// SPDX-FileCopyrightText: Copyright 2026 bbport contributors
// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later
// The server link's client (server_link.h): the link part of Yharnam Together's P2P transport
// (emulator/src/core/libraries/network/p2p_sockets.cpp at 5cef8e0c: ConfigureLink, SealLink,
// OnLinkDatagram, OnRedirect, StartWork, OnWelcome, OnMember, LinkHousekeeping), on a UDP socket
// and a thread of its own. The format, handshake and state are net_link.h's, unchanged.
// The peers' frames (Data) go to and come from the P2P transport (p2p_transport.cpp); with a
// party (BB_SHADNET_PARTY) the link keeps the Coop stream itself and says the party's hello there
// (coop_hello.h, as bloodborne_server_world.cpp's StreamTick does), so that shadNet hands the
// frames on between this party's games.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <deque>
#include <mutex>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include <cstdlib>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <fmt/format.h>

#include "common/logging/log.h"
#include "coop/coop_stream.h"
#include "coop_hello.h"
#include "net_link.h"
#include "server_link.h"

namespace Libraries::Net {
namespace {

namespace Link = Libraries::Net::Link;

// The link's housekeeping (hello, ping, outage checks) runs this often; a refused hello is said
// again every Link::RefusedHelloRetryMs, a lost one every Link::HelloRetryMs.
constexpr s64 LinkTickMs = 100;
// Datagrams from the server waiting for the online module, per stream (the streams resend).
constexpr size_t QueueLimit = 1024;
// The vport header Yharnam Together's P2P puts before a frame for a peer (source and destination,
// network order); shadNet reads it only for its logs. This port's frames carry their vports in
// the P2P codec's own header, so these are 0 and the peer drops them.
constexpr size_t VportHeaderSize = 4;

s64 NowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

std::string HostOf(u32 addr_nbo) {
    const u32 addr = ntohl(addr_nbo);
    return fmt::format("{}.{}.{}.{}", addr >> 24, (addr >> 16) & 0xFF, (addr >> 8) & 0xFF,
                       addr & 0xFF);
}

// The whole message on one line (the server's texts have a line per field).
std::string OneLine(std::string text) {
    for (size_t at = 0; (at = text.find('\n', at)) != std::string::npos;) {
        text.replace(at, 1, " | ");
    }
    return text;
}

class LinkClient {
public:
    static LinkClient& Instance() {
        static LinkClient client;
        return client;
    }

    void Configure(u32 server_addr_nbo, u16 server_port_nbo, std::string online_id,
                   std::string secret, std::string_view server_key) {
        const auto key = LinkAuth::KeyFromHex(server_key);
        {
            std::lock_guard lock(mutex);
            server = {server_addr_nbo, server_port_nbo};
            this->online_id = std::move(online_id);
            this->secret = std::move(secret);
            welcomed = false;
            hello_ms.reset();
            refusal.clear();
            warning.clear();
            auth = {};
            if (key) {
                auth.Pin(*key);
            }
            ticket.clear();
            other_keys = 0;
            ++work_generation;
        }
        ConfigureParty();
        LOG_INFO(Lib_Net, "Server link: to {}:{}", HostOf(server_addr_nbo), ntohs(server_port_nbo));
        if (key) {
            LOG_INFO(Lib_Net, "Server link: the server's key, from the launcher: {}", server_key);
        } else if (!server_key.empty()) {
            LOG_WARNING(Lib_Net, "Server link: '{}' is not a server key (64 hex digits)",
                        server_key);
        } else {
            LOG_INFO(Lib_Net, "Server link: no key for this server: its first cookie's is taken");
        }
        Start();
    }

    bool Configured() {
        std::lock_guard lock(mutex);
        return server.addr_nbo != 0 && server.port_nbo != 0;
    }

    void SetBuild(std::string build) {
        std::lock_guard lock(mutex);
        if (Link::SaysHelloAgainForBuild(this->build, build)) {
            welcomed = false;
            hello_ms.reset();
        }
        this->build = std::move(build);
    }

    void SetObserver(ServerLinkObserver observer) {
        this->observer.store(observer);
    }

    void SetDataSink(ServerLinkDataSink sink) {
        data_sink.store(sink);
    }

    bool SendData(u32 addr_nbo, u16 port_nbo, std::span<const u8> payload) {
        if (!Welcomed()) {
            return false;
        }
        std::vector<u8> frame(VportHeaderSize + payload.size());
        std::copy(payload.begin(), payload.end(), frame.begin() + VportHeaderSize);
        {
            std::lock_guard lock(mutex);
            ++data_out;
        }
        return SendSealed(Link::EncodeData(addr_nbo, port_nbo, frame));
    }

    bool PartyJoined() const {
        return party_joined.load();
    }

    // The Coop and Rpc streams' bodies for the server, sealed (nothing before the welcome: the
    // server would drop it; the streams send them again).
    bool SendCoop(std::span<const u8> body) {
        return SendSealed(Link::EncodeCoop(body));
    }
    bool SendRpc(std::span<const u8> body) {
        return SendSealed(Link::EncodeRpc(body));
    }

    int ReceiveCoop(void* out, u32 len) {
        return Take(coop_queue, out, len);
    }
    int ReceiveRpc(void* out, u32 len) {
        return Take(rpc_queue, out, len);
    }

    bool Welcomed() {
        std::lock_guard lock(mutex);
        return welcomed;
    }
    std::string Refusal() {
        std::lock_guard lock(mutex);
        return refusal;
    }
    std::string Warning() {
        std::lock_guard lock(mutex);
        return warning;
    }

private:
    LinkClient() = default;

    void Start() {
        std::lock_guard lock(start_mutex);
        if (sock >= 0) {
            return;
        }
        sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (sock < 0) {
            LOG_ERROR(Lib_Net, "Server link: no UDP socket");
            return;
        }
        sockaddr_in any{};
        any.sin_family = AF_INET;
        any.sin_addr.s_addr = htonl(INADDR_ANY);
        if (bind(sock, reinterpret_cast<sockaddr*>(&any), sizeof(any)) != 0) {
            LOG_ERROR(Lib_Net, "Server link: the UDP socket does not bind");
            close(sock);
            sock = -1;
            return;
        }
        running.store(true);
        std::thread{[this] { Run(); }}.detach();
    }

    void Run() {
        std::vector<u8> buffer(65536);
        while (running.load(std::memory_order_acquire)) {
            pollfd fd{sock, POLLIN, 0};
            if (poll(&fd, 1, static_cast<int>(LinkTickMs)) > 0 && (fd.revents & POLLIN)) {
                sockaddr_in from{};
                socklen_t from_size = sizeof(from);
                const ssize_t got = recvfrom(sock, buffer.data(), buffer.size(), 0,
                                             reinterpret_cast<sockaddr*>(&from), &from_size);
                if (got > 0) {
                    OnDatagram(from, {buffer.data(), static_cast<size_t>(got)});
                }
            }
            Housekeeping();
        }
    }

    void OnDatagram(const sockaddr_in& from, std::span<const u8> datagram) {
        const Link::ServerEndpoint endpoint = Server();
        if (from.sin_addr.s_addr != endpoint.addr_nbo || from.sin_port != endpoint.port_nbo) {
            return; // only the server's datagrams on this socket
        }
        if (const auto kind = Link::KindOf(datagram)) {
            OnLinkDatagram(*kind, datagram);
        }
    }

    // A datagram from the server: the hello's answer, a pong, news of another member's link, a
    // stream's body, a redirect.
    void OnLinkDatagram(Link::Kind kind, std::span<const u8> sealed) {
        std::vector<u8> datagram;
        bool other_key = false;
        std::optional<LinkAuth::Key> learned;
        {
            std::lock_guard lock(mutex);
            if (kind == Link::Kind::Cookie) {
                // The hello's answer without a cookie of ours: echoed in the next hello at once.
                // Never encrypted, so taken only while there is a hello to answer.
                LinkAuth::Key key{};
                if (const auto cookie = Link::DecodeCookie(sealed, nullptr, &key);
                    cookie && !welcomed) {
                    if (auth.TakeCookie(*cookie, key)) {
                        hello_ms.reset();
                    } else if (other_keys++ == 0) {
                        other_key = true;
                        LOG_ERROR(Lib_Net,
                                  "Server link: the server says another key than the one pinned "
                                  "for it ({}, pinned {}): no link",
                                  LinkAuth::HexOf(key), LinkAuth::HexOf(*auth.ServerKey()));
                    }
                }
                datagram.clear();
            } else if (auto plain = Link::Opened(auth, sealed);
                       plain && Link::KindOf(*plain) == kind) {
                datagram = std::move(*plain);
                learned = auth.TakeLearned();
            } else if (untagged++ < 20) {
                LOG_INFO(Lib_Net, "Server link: a datagram of kind {} that does not open: dropped",
                         static_cast<int>(kind));
            }
        }
        if (other_key) {
            Tell("refused", "the server's key is not the one pinned for it");
        }
        if (learned) {
            LOG_INFO(Lib_Net, "Server link: the server's key, trusted on first use: {}",
                     LinkAuth::HexOf(*learned));
        }
        if (datagram.empty()) {
            return;
        }
        switch (kind) {
        case Link::Kind::Welcome:
            if (const auto welcome = Link::DecodeWelcome(datagram)) {
                OnWelcome(*welcome);
            }
            return;
        case Link::Kind::Pong:
            if (const auto pong = Link::DecodePing(Link::Kind::Pong, datagram)) {
                std::optional<Link::LinkChange> back;
                {
                    std::lock_guard lock(mutex);
                    back = ping_meter.Pong(*pong, NowMs());
                }
                if (back) {
                    LOG_INFO(Lib_Net, "Server link: the server answers again after {} ms",
                             back->gap_ms);
                    Tell("back", fmt::format("gap_ms={}", back->gap_ms));
                }
            }
            return;
        case Link::Kind::Member:
            if (const auto member = Link::DecodeMember(datagram)) {
                OnMember(*member);
            }
            return;
        case Link::Kind::Coop:
            if (const auto body = Link::DecodeCoop(datagram)) {
                Push(coop_queue, *body);
            }
            return;
        case Link::Kind::Rpc:
            if (const auto body = Link::DecodeRpc(datagram)) {
                Push(rpc_queue, *body);
            }
            return;
        case Link::Kind::Work:
            if (const auto bits = Link::DecodeWork(datagram)) {
                StartWork(*bits);
            }
            return;
        case Link::Kind::Redirect:
            if (const auto redirect = Link::DecodeRedirect(datagram)) {
                OnRedirect(*redirect);
            }
            return;
        case Link::Kind::Data:
            if (const auto data = Link::DecodeData(datagram)) {
                OnData(*data);
            }
            return;
        default:
            return;
        }
    }

    // A region of shards: the server sends this game on to another shard, as after a restart:
    // a new cookie and handshake there with the same id and secret, the key it says pinned (it
    // came sealed by a server this game trusts), its ticket in the hellos.
    void OnRedirect(const Link::Redirect& redirect) {
        if (redirect.addr_nbo == 0 || redirect.port_nbo == 0) {
            return;
        }
        {
            std::lock_guard lock(mutex);
            server = {redirect.addr_nbo, redirect.port_nbo};
            welcomed = false;
            hello_ms.reset();
            refusal.clear();
            warning.clear();
            auth = {};
            auth.Pin(redirect.key);
            ticket = redirect.ticket;
            other_keys = 0;
            ++work_generation; // a work under way was for the other shard's cookie
        }
        const std::string host = HostOf(redirect.addr_nbo);
        LOG_INFO(Lib_Net, "Server link: sent on to the shard at {}:{} ({}), key {}", host,
                 ntohs(redirect.port_nbo), redirect.text, LinkAuth::HexOf(redirect.key));
        Tell("redirect", fmt::format("shard={}:{}", host, ntohs(redirect.port_nbo)));
    }

    // Hosted: this id has no account yet, and the server asks its first hello for work. On a
    // thread of its own (about a second's CPU, once per account); the hellos wait for it.
    void StartWork(int bits) {
        LinkAuth::Cookie cookie;
        std::string id;
        {
            std::lock_guard lock(mutex);
            if (welcomed || !auth.WorkAsked(bits)) {
                return;
            }
            cookie = auth.CookieToEcho();
            id = online_id;
        }
        LOG_INFO(Lib_Net, "Server link: a new account: the server asks for {} bits of work", bits);
        const u64 generation = ++work_generation;
        std::thread{[this, cookie, id, bits, generation] {
            const s64 started = NowMs();
            constexpr u64 Slice = u64{1} << 16;
            std::optional<u64> found;
            for (u64 from = 0; !found && work_generation.load() == generation; from += Slice) {
                found = LinkAuth::SolveWork(cookie, id, bits, from, Slice);
            }
            {
                std::lock_guard lock(mutex);
                if (work_generation.load() != generation) {
                    return;
                }
                auth.TakeWork(cookie, bits, found);
                hello_ms.reset();
            }
            LOG_INFO(Lib_Net, "Server link: the new account's work took {} ms", NowMs() - started);
        }}.detach();
    }

    void OnWelcome(const Link::Welcome& welcome) {
        bool first = false;
        bool repeated = false;
        {
            std::lock_guard lock(mutex);
            if (welcome.accepted) {
                first = !welcomed;
                welcomed = true;
                refusal.clear();
                repeated = warning == welcome.text;
                warning = welcome.text;
            } else {
                repeated = refusal == welcome.text;
                refusal = welcome.text;
            }
        }
        if (welcome.accepted) {
            if (first) {
                LOG_INFO(Lib_Net, "Server link: the server took this game's hello");
                Tell("welcome", welcome.text);
            }
            if (!welcome.text.empty() && !repeated) {
                LOG_WARNING(Lib_Net, "Server link: this game's installation differs: {}",
                            OneLine(welcome.text));
                Tell("differs", welcome.text);
            }
        } else if (!repeated) {
            LOG_ERROR(Lib_Net, "Server link: the server refused this game: {}",
                      OneLine(welcome.text));
            Tell("refused", welcome.text);
        }
    }

    void OnMember(const Link::Member& member) {
        const std::string host = HostOf(member.addr_nbo);
        const u16 port = ntohs(member.port_nbo);
        const char* event = "member-quiet";
        switch (member.state) {
        case Link::MemberState::Quiet:
            LOG_WARNING(Lib_Net, "Server link: nothing from {} ({}:{}) for {} ms",
                        member.online_id, host, port, member.gap_ms);
            break;
        case Link::MemberState::Back:
            event = "member-back";
            LOG_INFO(Lib_Net, "Server link: {} ({}:{}) heard again after {} ms", member.online_id,
                     host, port, member.gap_ms);
            break;
        case Link::MemberState::Gone:
            event = "member-gone";
            LOG_WARNING(Lib_Net, "Server link: {} ({}:{}) gone, nothing for {} ms",
                        member.online_id, host, port, member.gap_ms);
            break;
        }
        Tell(event, fmt::format("member={} peer={}:{} gap_ms={}", member.online_id, host, port,
                                member.gap_ms));
    }

    // A peer's frame, from its virtual address: to the P2P transport without the vport header.
    void OnData(const Link::Data& data) {
        if (data.frame.size() <= VportHeaderSize) {
            return;
        }
        const auto payload = data.frame.subspan(VportHeaderSize);
        bool first = false;
        {
            std::lock_guard lock(mutex);
            first = data_in++ == 0;
        }
        if (first) {
            LOG_INFO(Lib_Net, "Server link: the first frame from a peer ({}:{}, {} bytes)",
                     HostOf(data.addr_nbo), ntohs(data.port_nbo), payload.size());
        }
        if (const auto sink = data_sink.load()) {
            sink(data.addr_nbo, data.port_nbo, payload.data(), static_cast<u32>(payload.size()));
        }
    }

    // BB_SHADNET_PARTY: the party for the Coop hello ("<name>:<secret>", the same in every game
    // of the party). Without one the Coop bodies wait for ServerCoopReceive, as before.
    void ConfigureParty() {
        const char* value = std::getenv("BB_SHADNET_PARTY");
        std::string wanted = value != nullptr ? value : "";
        std::lock_guard lock(coop_mutex);
        if (wanted == party && coop_stream) {
            return;
        }
        party = std::move(wanted);
        party_joined.store(false);
        coop_stream.reset();
        if (party.empty()) {
            return;
        }
        if (party.find(':') == std::string::npos || party.front() == ':') {
            LOG_WARNING(Lib_Net, "Server link: BB_SHADNET_PARTY is not <name>:<secret>: no party");
            party.clear();
            return;
        }
        std::string id;
        {
            std::lock_guard state_lock(mutex);
            id = online_id;
        }
        std::random_device device;
        run = device() | 1u;
        coop_stream.emplace(id, run);
        coop_hello_due = true;
        LOG_INFO(Lib_Net, "Server link: party '{}' (run {:#x})",
                 party.substr(0, party.find(':')), run);
    }

    // The Coop stream with a party: the server's messages in, the hello out (again when the
    // stream starts over: the server restarted or lost this game), the stream's frames to send.
    void CoopTick(s64 now_ms) {
        std::vector<std::vector<u8>> bodies;
        {
            std::lock_guard lock(queue_mutex);
            while (!coop_queue.empty()) {
                bodies.push_back(std::move(coop_queue.front()));
                coop_queue.pop_front();
            }
        }
        std::vector<std::vector<u8>> out;
        std::optional<CoopHello::Welcome> answer;
        bool restarted = false;
        std::string online;
        {
            std::lock_guard state_lock(mutex);
            online = online_id;
        }
        {
            std::lock_guard lock(coop_mutex);
            if (!coop_stream) {
                return;
            }
            for (const auto& body : bodies) {
                for (const auto& message : coop_stream->Receive(body, now_ms)) {
                    if (auto welcome = CoopHello::DecodeWelcome(message)) {
                        answer = std::move(welcome);
                    }
                }
            }
            if (coop_stream->TakeRestarted()) {
                restarted = true;
                coop_hello_due = true;
            }
            if (coop_hello_due) {
                coop_hello_due = false;
                CoopHello::Hello hello;
                hello.party = party;
                for (const char c : online) {
                    hello.member += fmt::format("{:02x}", static_cast<u8>(c));
                }
                hello.run = run;
                coop_stream->Send(CoopHello::EncodeHello(hello), now_ms);
            }
            out = coop_stream->Flush(now_ms);
        }
        if (restarted) {
            party_joined.store(false);
            LOG_WARNING(Lib_Net, "Server link: shadNet started the Coop stream over: the party's "
                                 "hello again");
        }
        if (answer) {
            party_joined.store(answer->accepted);
            if (answer->accepted) {
                LOG_INFO(Lib_Net, "Server link: in the party: the peers' frames go through");
                Tell("party", "");
            } else {
                LOG_ERROR(Lib_Net, "Server link: the server refused the party: {}",
                          OneLine(answer->text));
                Tell("party-refused", answer->text);
            }
        }
        for (const auto& body : out) {
            SendCoop(body);
        }
    }

    bool HasParty() {
        std::lock_guard lock(coop_mutex);
        return coop_stream.has_value();
    }

    // The hello (until the server takes it), the ping, and the outage and round trip lines.
    void Housekeeping() {
        const s64 now_ms = NowMs();
        if (now_ms - tick_ms < LinkTickMs) {
            return;
        }
        tick_ms = now_ms;
        std::vector<std::vector<u8>> datagrams;
        Link::ServerEndpoint endpoint;
        std::optional<Link::LinkChange> quiet;
        std::optional<Link::PingSummary> summary;
        {
            std::lock_guard lock(mutex);
            endpoint = server;
            if (endpoint.addr_nbo == 0 || endpoint.port_nbo == 0) {
                return;
            }
            if (!auth.Working() &&
                Link::HelloDue(welcomed, hello_ms, !refusal.empty(), now_ms)) {
                hello_ms = now_ms;
                datagrams.push_back(
                    Link::HelloDatagram(auth, online_id, build, secret, FreshKey(), ticket));
            }
            if (const auto ping = ping_meter.Due(now_ms)) {
                if (auto sealed = Link::Sealed(auth, Link::Encode(Link::Kind::Ping, *ping))) {
                    datagrams.push_back(std::move(*sealed));
                }
            }
            quiet = ping_meter.Check(now_ms);
            if (quiet) {
                // The server may have restarted and forgotten this game: say hello again, on a
                // new session (the old one stays in use until the server welcomes it).
                welcomed = false;
                auth.Restart();
            }
            summary = ping_meter.TakeSummary(now_ms);
        }
        for (const auto& datagram : datagrams) {
            Transmit(endpoint, datagram);
        }
        if (Welcomed() && HasParty()) {
            CoopTick(now_ms);
        }
        if (quiet) {
            LOG_WARNING(Lib_Net, "Server link: no answer from the server for {} ms", quiet->gap_ms);
            Tell("quiet", fmt::format("gap_ms={}", quiet->gap_ms));
        }
        if (summary) {
            LOG_INFO(Lib_Net,
                     "Server link: round trip {}/{}/{} ms (min/avg/max), {} of {} pings answered",
                     summary->min_ms, summary->avg_ms, summary->max_ms, summary->pongs,
                     summary->pings);
            Tell("rtt", fmt::format("min_ms={} avg_ms={} max_ms={} pongs={} pings={}",
                                    summary->min_ms, summary->avg_ms, summary->max_ms,
                                    summary->pongs, summary->pings));
        }
    }

    bool SendSealed(std::vector<u8> datagram) {
        Link::ServerEndpoint endpoint;
        std::optional<std::vector<u8>> sealed;
        {
            std::lock_guard lock(mutex);
            endpoint = server;
            if (endpoint.addr_nbo == 0 || endpoint.port_nbo == 0) {
                return false;
            }
            sealed = Link::Sealed(auth, std::move(datagram));
        }
        if (!sealed) {
            return true; // no session yet: the stream sends it again
        }
        return Transmit(endpoint, *sealed);
    }

    bool Transmit(const Link::ServerEndpoint& endpoint, std::span<const u8> datagram) {
        if (sock < 0) {
            return false;
        }
        sockaddr_in dest{};
        dest.sin_family = AF_INET;
        dest.sin_addr.s_addr = endpoint.addr_nbo;
        dest.sin_port = endpoint.port_nbo;
        return sendto(sock, datagram.data(), datagram.size(), 0,
                      reinterpret_cast<const sockaddr*>(&dest), sizeof(dest)) ==
               static_cast<ssize_t>(datagram.size());
    }

    // A new ephemeral key for a hello's handshake (the system's random source).
    static LinkAuth::Key FreshKey() {
        std::random_device device;
        LinkAuth::Key key;
        for (u8& byte : key) {
            byte = static_cast<u8>(device());
        }
        return key;
    }

    Link::ServerEndpoint Server() {
        std::lock_guard lock(mutex);
        return server;
    }

    void Tell(std::string_view event, const std::string& detail) {
        if (const auto tell = observer.load()) {
            tell(event, detail);
        }
    }

    void Push(std::deque<std::vector<u8>>& queue, std::span<const u8> body) {
        std::lock_guard lock(queue_mutex);
        if (queue.size() >= QueueLimit) {
            queue.pop_front(); // the stream resends what was lost
        }
        queue.emplace_back(body.begin(), body.end());
    }

    int Take(std::deque<std::vector<u8>>& queue, void* out, u32 len) {
        std::lock_guard lock(queue_mutex);
        if (queue.empty()) {
            return -1;
        }
        std::vector<u8> body = std::move(queue.front());
        queue.pop_front();
        const size_t size = std::min<size_t>(body.size(), len);
        std::memcpy(out, body.data(), size);
        return static_cast<int>(size);
    }

    std::mutex start_mutex;
    int sock = -1;
    std::atomic<bool> running{false};

    std::mutex mutex; // the link's state below
    Link::ServerEndpoint server;
    std::string online_id;
    std::string secret;
    std::string build;
    LinkAuth::Client auth;
    bool welcomed = false;
    std::optional<s64> hello_ms;
    std::string refusal;
    std::string warning;
    std::vector<u8> ticket;
    u32 other_keys = 0;
    u32 untagged = 0;
    Link::PingMeter ping_meter;
    s64 tick_ms = 0;
    std::atomic<u64> work_generation{0};
    std::atomic<ServerLinkObserver> observer{nullptr};
    std::atomic<ServerLinkDataSink> data_sink{nullptr};
    u64 data_in = 0;
    u64 data_out = 0;

    std::mutex coop_mutex; // the party's Coop stream below (the link's thread, and Configure)
    std::string party;
    u32 run = 0;
    std::optional<BloodborneCoop::CoopStream> coop_stream;
    bool coop_hello_due = false;
    std::atomic<bool> party_joined{false};

    std::mutex queue_mutex;
    std::deque<std::vector<u8>> coop_queue;
    std::deque<std::vector<u8>> rpc_queue;
};

} // namespace

void ConfigureServerLink(u32 server_addr_nbo, u16 server_port_nbo, std::string online_id,
                         std::string secret, std::string_view server_key) {
    if (server_addr_nbo == 0 || server_port_nbo == 0) {
        return;
    }
    LinkClient::Instance().Configure(server_addr_nbo, server_port_nbo, std::move(online_id),
                                     std::move(secret), server_key);
}

bool ServerLinkConfigured() {
    return LinkClient::Instance().Configured();
}

void SetServerLinkBuild(std::string build) {
    LinkClient::Instance().SetBuild(std::move(build));
}

void SetServerLinkObserver(ServerLinkObserver observer) {
    LinkClient::Instance().SetObserver(observer);
}

bool ServerCoopSend(const void* body, u32 len) {
    return LinkClient::Instance().SendCoop({static_cast<const u8*>(body), len});
}

int ServerCoopReceive(void* body, u32 len) {
    return LinkClient::Instance().ReceiveCoop(body, len);
}

bool ServerRpcSend(const void* body, u32 len) {
    return LinkClient::Instance().SendRpc({static_cast<const u8*>(body), len});
}

int ServerRpcReceive(void* body, u32 len) {
    return LinkClient::Instance().ReceiveRpc(body, len);
}

bool ServerLinkWelcomed() {
    return LinkClient::Instance().Welcomed();
}

std::string ServerLinkRefusal() {
    return LinkClient::Instance().Refusal();
}

std::string ServerLinkWarning() {
    return LinkClient::Instance().Warning();
}

bool ServerLinkSendData(u32 addr_nbo, u16 port_nbo, const void* frame, u32 len) {
    return LinkClient::Instance().SendData(addr_nbo, port_nbo,
                                           {static_cast<const u8*>(frame), len});
}

void SetServerLinkDataSink(ServerLinkDataSink sink) {
    LinkClient::Instance().SetDataSink(sink);
}

bool ServerLinkPartyJoined() {
    return LinkClient::Instance().PartyJoined();
}

} // namespace Libraries::Net
