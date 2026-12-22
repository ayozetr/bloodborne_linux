// SPDX-FileCopyrightText: Copyright 2026 bbport contributors
// SPDX-License-Identifier: GPL-2.0-or-later
// The GParam integer blends with equal values kept (gpu/games/bloodborne/gparam_blend.h).
//
// The game's blend truncates float(value) * t + float(backup) * (1 - t): with both values 3 some t
// give 2.9999998, so 2. Above 30 FPS such t came between the two states, and a lookup table id and
// a blur's base sample count came out one less. These tests find such a t, check that the game's
// formula gives one less there and the blend does not, and that every other case is the game's.
#include "games/bloodborne/gparam_blend.h"

#include <cassert>
#include <cstddef>
#include <cstring>
#include <cstdint>
#include <cstdio>

using namespace BbGParamBlend;

int main() {
    // A t where the game's sum for 3 and 3 truncates to 2.
    float bad = -1.0f;
    for (int i = 1; i < 1000 && bad < 0.0f; ++i) {
        const float t = float(i) / 1000.0f;
        if (Trunc32(Mix(3.0f, 3.0f, t)) == 2) {
            bad = t;
        }
    }
    assert(bad > 0.0f);                                   // the game's formula loses one there
    assert(Blend<std::uint32_t>(3, 3, bad) == 3);         // the blend keeps it
    assert(Blend<std::int16_t>(3, 3, bad) == 3);
    assert(Blend<std::uint8_t>(3, 3, bad) == 3);
    assert(BlendRgba8(0x03030303u, 0x03030303u, bad) == 0x03030303u);

    // The ends, as the game's: the backup at t <= 0, the value at t >= 1.
    assert(Blend<std::uint32_t>(10, 2, 0.0f) == 2);
    assert(Blend<std::uint32_t>(10, 2, -1.0f) == 2);
    assert(Blend<std::uint32_t>(10, 2, 1.0f) == 10);
    assert(Blend<std::uint32_t>(10, 2, 2.0f) == 10);
    assert(BlendRgba8(0x11223344u, 0x55667788u, 0.0f) == 0x55667788u);
    assert(BlendRgba8(0x11223344u, 0x55667788u, 1.0f) == 0x11223344u);

    // Different values: the game's truncated mix, to the bit.
    for (int i = 1; i < 100; ++i) {
        const float t = float(i) / 100.0f;
        assert(Blend<std::uint32_t>(1000, 7, t) == std::uint32_t(Trunc64(Mix(1000.0f, 7.0f, t))));
        assert(Blend<std::int32_t>(-50, 40, t) == Trunc32(Mix(-50.0f, 40.0f, t)));
        assert(Blend<std::int8_t>(-100, 100, t) == std::int8_t(Trunc32(Mix(-100.0f, 100.0f, t))));
        assert(Blend<std::uint16_t>(60000, 1, t) == std::uint16_t(Trunc32(Mix(60000.0f, 1.0f, t))));
        assert(Blend<std::int64_t>(-(std::int64_t{1} << 40), 5, t) ==
               Trunc64(Mix(float(-(std::int64_t{1} << 40)), 5.0f, t)));
    }
    assert(Blend<std::uint32_t>(10, 0, 0.5f) == 5);

    // u64 past 2^63: the game's unsigned conversion.
    const std::uint64_t big = (std::uint64_t{1} << 63) + (std::uint64_t{1} << 62);
    assert(Blend<std::uint64_t>(big, big, 0.5f) == big);
    assert(Blend<std::uint64_t>(big, 0, 1.0f) == big);
    assert(Blend<std::uint64_t>(std::uint64_t{1} << 63, 0, 0.5f) == std::uint64_t{1} << 62);
    assert(Blend<std::uint64_t>(~std::uint64_t{0} - 1023, (std::uint64_t{1} << 63) + 4096, 0.75f) >=
           std::uint64_t{1} << 63);

    // RGBA8: each byte on its own, an equal one kept.
    const std::uint32_t mixed = BlendRgba8(0x03FF0003u, 0x03000003u, bad);
    assert((mixed & 0xFFu) == 0x03u && (mixed >> 24) == 0x03u);
    assert(((mixed >> 16) & 0xFFu) == std::uint8_t(Trunc32(Mix(255.0f, 0.0f, bad))));

    // The lookup: the node holding the id, else none.
    struct Node {
        std::uint8_t pad[0x10];
        std::uint64_t next;
        std::uint32_t id;
        std::uint32_t value;
    };
    static_assert(offsetof(Node, next) == 0x10 && offsetof(Node, id) == 0x18 &&
                  offsetof(Node, value) == 0x1c);
    Node second{{}, 0, 7, 70}, first{{}, reinterpret_cast<std::uint64_t>(&second), 5, 50};
    std::uint8_t self[0x38] = {};
    const std::uint64_t head = reinterpret_cast<std::uint64_t>(&first);
    std::memcpy(self + 0x30, &head, sizeof(head));
    const auto base = reinterpret_cast<std::uint64_t>(self);
    assert(FindNode(base, 5) == reinterpret_cast<const std::uint8_t*>(&first));
    assert(FindNode(base, 7) == reinterpret_cast<const std::uint8_t*>(&second));
    assert(FindNode(base, 9) == nullptr);

    std::printf("gparam-blend-test: passed (3 and 3 at t=%g: the game's 2, kept 3)\n", double(bad));
    return 0;
}
