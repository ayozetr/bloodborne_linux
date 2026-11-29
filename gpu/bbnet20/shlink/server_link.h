// SPDX-FileCopyrightText: Copyright 2026 bbport contributors
// SPDX-License-Identifier: GPL-2.0-or-later
// The Seamless Hunt server link from the game's side (net_link.h): one UDP link to shadNet's link
// port that signs the player in and carries shadNet's calls (the Rpc tunnel) and the server's own
// messages (Coop). The API of Yharnam Together's server_link.h, kept so its rpc_bridge.cpp and
// later its co-op build as they are; there the link lives in the P2P transport, here it has a
// socket and a thread of its own (link_client.cpp) until the game's peers go through it too.

#pragma once

#include <string>
#include <string_view>

#include "common/types.h"

namespace Libraries::Net {

// shadNet's link UDP port, this game's online id and its secret (the hello signs the player in),
// and the server's public key (64 hex digits, BB_SHADNET_SERVER_KEY; none, or not a key: the
// first cookie's, kept once a welcome proves it). Starts the link; again: the link starts over.
void ConfigureServerLink(u32 server_addr_nbo, u16 server_port_nbo, std::string online_id,
                         std::string secret = {}, std::string_view server_key = {});
// Whether ConfigureServerLink was called (the online module goes through the link).
bool ServerLinkConfigured();
// Which game this is, for the hello (build_fingerprint.h): shadNet refuses another build.
void SetServerLinkBuild(std::string build);
// The link's events ("welcome", "refused", "differs", "quiet", "back", "member-quiet",
// "member-back", "member-gone", "rtt", "redirect").
using ServerLinkObserver = void (*)(std::string_view event, std::string_view detail);
void SetServerLinkObserver(ServerLinkObserver observer);
// The server's own messages (the link's Coop kind): one stream frame's body each way. Send is
// false while there is no link; Receive gives one body (its size, -1 when none waits).
bool ServerCoopSend(const void* body, u32 len);
int ServerCoopReceive(void* body, u32 len);
// The Rpc tunnel's frames (coop/rpc_tunnel.h), the same way. Send works before the server's
// welcome (the server drops them until then; the stream sends them again).
bool ServerRpcSend(const void* body, u32 len);
int ServerRpcReceive(void* body, u32 len);
// Whether the server took this game's hello (it may restart: then false until it does again).
bool ServerLinkWelcomed();
// Why the server refused this game's hello, empty while it did not.
std::string ServerLinkRefusal();
// What the server's welcome warned of (another installation than the others'), or empty.
std::string ServerLinkWarning();

// The peers' frames (the link's Data kind): with the link every P2P datagram for a peer goes to
// the server, addressed to the peer's virtual address (net_link.h VirtualAddress, what shadNet's
// rooms and signaling give for a linked game), and the server hands it on inside the same party
// only (the Coop hello's, BB_SHADNET_PARTY). Send is false while the server has not taken this
// game's hello (the game sends its own again). The sink gets each frame from a peer with the
// peer's virtual address, on the link's thread.
bool ServerLinkSendData(u32 addr_nbo, u16 port_nbo, const void* frame, u32 len);
using ServerLinkDataSink = void (*)(u32 addr_nbo, u16 port_nbo, const u8* frame, u32 len);
void SetServerLinkDataSink(ServerLinkDataSink sink);
// Whether the server took the Coop hello of this game's party (BB_SHADNET_PARTY,
// "<name>:<secret>"; false without one).
bool ServerLinkPartyJoined();

// rpc_bridge.cpp: a listener on 127.0.0.1 whose one connection is carried through the link's Rpc
// tunnel to shadNet's TCP side. The port to give the shadNet client (0: none).
u16 StartRpcBridge();

} // namespace Libraries::Net
