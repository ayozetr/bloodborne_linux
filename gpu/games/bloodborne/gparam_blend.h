// SPDX-FileCopyrightText: Copyright 2026 bbport contributors
// SPDX-License-Identifier: GPL-2.0-or-later
// Bloodborne: the blend of a GParam's integer values between two states (its pfnBlend, vtable
// +0x88, one per type: 0x291b690 RGBA8, 0x2922a30 u64, 0x29235e0 u32, 0x2924140 u16, 0x2924c80
// u8, 0x29257c0 i64, 0x29262f0 i32, 0x2926e50 i16, 0x2927980 i8 in 01.09).
//
// The game's: the value of `id` in the list at self+0x30 (next +0x10, id +0x18, the value +0x1c,
// +0x20 for 64-bit ones), `backup` at t <= 0, that value at t >= 1, else
// trunc(float(value) * t + float(backup) * (1 - t)), each byte on its own for RGBA8. With both the
// same the sum is not always that value again: 3 * t + 3 * (1 - t) is 2.9999998 at some t, and
// truncated 2. At 30 FPS t is 0 or 1 at the moments that matter; above it, the frames in between
// gave a lookup table id (the blue flashes in the Research Hall) and a blur's base sample count
// (3 -> 2, which Yebis' kernel does not finish with: InstallKernelSampleClamp) one less.
// Here the same, but equal values stay what they are. Found by lapothecary/bloodborne-pc-vulkan
// (d4e38315); written again here, with the processor's own truncations so every other result is
// the game's to the bit.
#pragma once

#include <cstdint>
#include <cstring>
#include <type_traits>
#include <xmmintrin.h>
#include <emmintrin.h>

namespace BbGParamBlend {

inline std::int32_t Trunc32(float x) {
    return _mm_cvttss_si32(_mm_set_ss(x)); // vcvttss2si to a 32-bit register
}
inline std::int64_t Trunc64(float x) {
    return _mm_cvttss_si64(_mm_set_ss(x)); // vcvttss2si to a 64-bit register
}

/// float(value) * t + float(backup) * (1 - t), in the game's order.
inline float Mix(float value, float backup, float t) {
    const float a = value * t;
    const float b = backup * (1.0f - t);
    return a + b;
}

/// One value of type T between `backup` and `value` at `t`, as the game's blend gives it, but
/// `value` when both are equal.
template <typename T>
T Blend(T value, T backup, float t) {
    if (t <= 0.0f) {
        return backup;
    }
    if (t >= 1.0f) {
        return value;
    }
    if (value == backup) {
        return value;
    }
    const float mixed = Mix(static_cast<float>(value), static_cast<float>(backup), t);
    if constexpr (std::is_same_v<T, std::uint64_t>) {
        // The game's unsigned conversion: past 2^63, 2^63 off and the top bit set again.
        constexpr float Top = 9223372036854775808.0f;
        if (mixed >= Top) {
            return static_cast<T>(Trunc64(mixed - Top)) ^ (std::uint64_t{1} << 63);
        }
        return static_cast<T>(Trunc64(mixed));
    } else if constexpr (sizeof(T) == 8 || std::is_same_v<T, std::uint32_t>) {
        return static_cast<T>(Trunc64(mixed)); // u32: to a 64-bit register, its low half kept
    } else {
        return static_cast<T>(Trunc32(mixed));
    }
}

/// RGBA8: each byte on its own; at t <= 0 or t >= 1 the whole word, as the game's.
inline std::uint32_t BlendRgba8(std::uint32_t value, std::uint32_t backup, float t) {
    if (t <= 0.0f) {
        return backup;
    }
    if (t >= 1.0f) {
        return value;
    }
    std::uint32_t out = 0;
    for (int shift = 0; shift < 32; shift += 8) {
        const auto v = std::uint8_t(value >> shift), b = std::uint8_t(backup >> shift);
        const std::uint8_t c = v == b ? v : std::uint8_t(Trunc32(Mix(float(v), float(b), t)));
        out |= std::uint32_t(c) << shift;
    }
    return out;
}

/// The list node holding `id` in the GParam at `self`, or null (the game's lookup).
inline const std::uint8_t* FindNode(std::uint64_t self, std::uint32_t id) {
    std::uint64_t node = 0;
    std::memcpy(&node, reinterpret_cast<const void*>(self + 0x30), sizeof(node));
    while (node) {
        std::uint32_t node_id = 0;
        std::memcpy(&node_id, reinterpret_cast<const void*>(node + 0x18), sizeof(node_id));
        if (node_id == id) {
            return reinterpret_cast<const std::uint8_t*>(node);
        }
        std::memcpy(&node, reinterpret_cast<const void*>(node + 0x10), sizeof(node));
    }
    return nullptr;
}

} // namespace BbGParamBlend
