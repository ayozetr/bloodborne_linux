# Seamless Hunt server link

The datagram format, handshake and encryption of the server link that Seamless Hunt's shadNet
uses since BBSC 1.4.0 (link version 4): each game keeps one UDP link to the server, and its
sign-in, its peers' packets and its shadNet calls all go through it. Taken unchanged from
[Yharnam Together](https://github.com/Amanises-Yharnam-Together/BBSC-Yharnam-Together) at
5cef8e0c (GPL-2.0-or-later), where the game and the server share these files:

| Here | There |
|---|---|
| `net_link.h` | `emulator/src/core/libraries/network/net_link.h` (the game's side) |
| `coop/link_auth.h`, `coop/coop_types.h`, `coop/link_crypto.cpp` | `server/coop/` (both sides) |
| `coop/rpc_tunnel.h`, `coop/coop_stream.h`, `coop/game_link.h` | `server/coop/` (the Rpc tunnel and the reliable stream under it) |
| `rpc_bridge.cpp` | `emulator/src/core/libraries/network/rpc_bridge.cpp` (its includes only changed) |
| `coop/monocypher/` | `server/coop/monocypher/`, [Monocypher](https://monocypher.org) 4.0.3 (BSD-2-Clause or CC0-1.0) |
| `../../../tests/contracts/server_link_frames.txt` | `server/tests/contracts/` (the datagrams both sides' tests check) |
| `../../../tests/test_server_link.cpp` | `emulator/tests/network/test_net_link.cpp`, built with `tests/gtest_lite.h` instead of GoogleTest |

The port's own, from the link part of their `p2p_sockets.cpp`: `server_link.h` (their API, kept
so their code builds against it) and `link_client.cpp`, the link on a UDP socket and a thread of its
own, since this port's P2P transport is shadPS4 0.20's. `BB_SHADNET_LINK=1` turns it on
(np_handler.cpp: the shadNet client connects to the Rpc bridge, the hello signs in with
`BB_SHADNET_NPID` and `BB_SHADNET_PASSWORD`, the account's id and secret). `shlink-probe`
(`link_probe.cpp`) does the same without the game and reads shadNet's first packet through the
tunnel.

Keep the copied files unchanged so a newer copy can replace them as they are; `server-link-test` checks them
against the contract file (Noise_NK_25519_ChaChaPoly_BLAKE2b, with vectors made by Python's
`cryptography`, not by this code).
