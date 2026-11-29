// SPDX-FileCopyrightText: Copyright 2026 bbport contributors
// SPDX-License-Identifier: GPL-2.0-or-later
// The two messages of Yharnam Together's co-op protocol (server/coop/coop.proto at 5cef8e0c) that
// the server link needs for the peers' frames: the game's Hello, which names its party (shadNet
// hands a Data frame on only between games of one party), and the server's Welcome. Both in an
// Envelope (field 1 hello, 2 welcome), in protobuf's wire format by hand, so the port needs no
// protobuf library for them. The rest of the protocol (the party's world) is not this port's yet:
// any other Envelope the server sends is skipped.

#pragma once

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "common/types.h"

namespace Libraries::Net::CoopHello {

// coop.proto Protocol.PROTOCOL_CURRENT: the server refuses a hello of another.
constexpr u32 Protocol = 8;

struct Hello {
    std::string party;  // "<name>:<secret>"
    std::string member; // the online id in hex (the server checks it is the signed-in account's)
    u32 run = 0;        // this run of the game: a restart is a new run
    bool host = false;  // it hosts the session (the party's world: not this port's)
};

struct Welcome {
    bool accepted = false;
    std::string text; // why not
};

namespace Detail {

inline void PutVarint(std::vector<u8>& out, u64 value) {
    while (value >= 0x80) {
        out.push_back(static_cast<u8>(value | 0x80));
        value >>= 7;
    }
    out.push_back(static_cast<u8>(value));
}

inline void PutTag(std::vector<u8>& out, u32 field, u32 wire) {
    PutVarint(out, (u64{field} << 3) | wire);
}

inline void PutBytes(std::vector<u8>& out, u32 field, std::span<const u8> bytes) {
    PutTag(out, field, 2);
    PutVarint(out, bytes.size());
    out.insert(out.end(), bytes.begin(), bytes.end());
}

inline void PutString(std::vector<u8>& out, u32 field, std::string_view text) {
    if (!text.empty()) {
        PutBytes(out, field, {reinterpret_cast<const u8*>(text.data()), text.size()});
    }
}

inline void PutUint(std::vector<u8>& out, u32 field, u64 value) {
    if (value != 0) {
        PutTag(out, field, 0);
        PutVarint(out, value);
    }
}

inline bool GetVarint(std::span<const u8>& in, u64* value) {
    u64 result = 0;
    for (int shift = 0; shift < 64; shift += 7) {
        if (in.empty()) {
            return false;
        }
        const u8 byte = in.front();
        in = in.subspan(1);
        result |= u64{byte & 0x7Fu} << shift;
        if ((byte & 0x80) == 0) {
            *value = result;
            return true;
        }
    }
    return false;
}

// One field: its number, wire type, and its value (a varint's in *number, a length-delimited
// one's in *bytes). False on a malformed message or a wire type other than 0, 1, 2 and 5.
inline bool GetField(std::span<const u8>& in, u32* field, u32* wire, u64* number,
                     std::span<const u8>* bytes) {
    u64 tag = 0;
    if (!GetVarint(in, &tag) || (tag >> 3) == 0 || (tag >> 3) > 0x1FFFFFFF) {
        return false;
    }
    *field = static_cast<u32>(tag >> 3);
    *wire = static_cast<u32>(tag & 7);
    switch (*wire) {
    case 0:
        return GetVarint(in, number);
    case 1:
    case 5: {
        const size_t size = *wire == 1 ? 8 : 4;
        if (in.size() < size) {
            return false;
        }
        in = in.subspan(size);
        return true;
    }
    case 2: {
        u64 size = 0;
        if (!GetVarint(in, &size) || size > in.size()) {
            return false;
        }
        *bytes = in.first(static_cast<size_t>(size));
        in = in.subspan(static_cast<size_t>(size));
        return true;
    }
    default:
        return false;
    }
}

} // namespace Detail

// An Envelope holding the hello.
inline std::vector<u8> EncodeHello(const Hello& hello) {
    std::vector<u8> body;
    Detail::PutUint(body, 1, Protocol);
    Detail::PutString(body, 2, hello.party);
    Detail::PutString(body, 3, hello.member);
    Detail::PutUint(body, 4, hello.run);
    Detail::PutUint(body, 5, hello.host ? 1 : 0);
    // 6, enemy_owner: false (the port runs none of phase 4's enemy owners).
    std::vector<u8> envelope;
    Detail::PutBytes(envelope, 1, body);
    return envelope;
}

// The Welcome in an Envelope, or nothing when the Envelope holds another message.
inline std::optional<Welcome> DecodeWelcome(std::span<const u8> envelope) {
    std::optional<std::span<const u8>> found;
    while (!envelope.empty()) {
        u32 field = 0, wire = 0;
        u64 number = 0;
        std::span<const u8> bytes;
        if (!Detail::GetField(envelope, &field, &wire, &number, &bytes)) {
            return std::nullopt;
        }
        if (field == 2 && wire == 2) {
            found = bytes;
        }
    }
    if (!found) {
        return std::nullopt;
    }
    Welcome welcome;
    std::span<const u8> in = *found;
    while (!in.empty()) {
        u32 field = 0, wire = 0;
        u64 number = 0;
        std::span<const u8> bytes;
        if (!Detail::GetField(in, &field, &wire, &number, &bytes)) {
            return std::nullopt;
        }
        if (field == 1 && wire == 0) {
            welcome.accepted = number != 0;
        } else if (field == 2 && wire == 2) {
            welcome.text.assign(bytes.begin(), bytes.end());
        }
    }
    return welcome;
}

} // namespace Libraries::Net::CoopHello
