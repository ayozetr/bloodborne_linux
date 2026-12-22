// SPDX-FileCopyrightText: Copyright 2026 bbport contributors
// SPDX-License-Identifier: GPL-2.0-or-later
// Bloodborne: the GParam integer blends with equal values kept (gparam_blend.h).

#include "common/types.h"
#include "shim/bb_env.h"
#include "bbport_guest_hooks.h"
#include "bbport_settings.h"
#include "bbport_guest_code.h"
#include "bbport_heap_sites.h"
#include "bbport_toggles.h"
#include "bbport_fx_init_clear.h"
#include "bbport_effect_flags.h"
#include "platform/gnm/gnm.h"
#include "bbport_engine_fixes.h"
#include "bbport_guest_code_hooks.h"
#include "games/bloodborne/gparam_blend.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <pthread.h>
#include <sys/mman.h>
#include <unistd.h>
#include <utility>
#include "games/bloodborne/hooks_internal.h"

namespace BbGuestHooks {
namespace {

/// The game's pfnBlend: (self, id, backup, destination, t); false when the GParam has no `id`.
template <typename T, u64 ValueOffset>
bool PS4_SYSV_ABI GParamBlend(u64 self, u32 id, const T* backup, T* destination, float t) {
    const u8* node = BbGParamBlend::FindNode(self, id);
    if (!node) {
        return false;
    }
    T value;
    std::memcpy(&value, node + ValueOffset, sizeof(value));
    *destination = BbGParamBlend::Blend<T>(value, *backup, t);
    return true;
}

bool PS4_SYSV_ABI GParamBlendRgba8(u64 self, u32 id, const u32* backup, u32* destination, float t) {
    const u8* node = BbGParamBlend::FindNode(self, id);
    if (!node) {
        return false;
    }
    u32 value;
    std::memcpy(&value, node + 0x1c, sizeof(value));
    *destination = BbGParamBlend::BlendRgba8(value, *backup, t);
    return true;
}

struct BlendSite {
    u64 offset;
    u64 host;
};

} // namespace

/// Each of the nine blends jumps to its host version (the game's first instructions checked:
/// mov rax, [rdi+0x30]; jmp short). BB_GPARAM_BLEND_FIX=0: the game's own. Returns how many.
int InstallGParamBlendFix() {
    if (bb_env_off("BB_GPARAM_BLEND_FIX")) {
        return 0;
    }
    static constexpr std::array<u8, 6> entry = {0x48, 0x8b, 0x47, 0x30, 0xeb, 0x0e};
    const std::array<BlendSite, 9> sites{{
        {0x291b690, reinterpret_cast<u64>(&GParamBlendRgba8)},
        {0x2922a30, reinterpret_cast<u64>(&GParamBlend<std::uint64_t, 0x20>)},
        {0x29235e0, reinterpret_cast<u64>(&GParamBlend<std::uint32_t, 0x1c>)},
        {0x2924140, reinterpret_cast<u64>(&GParamBlend<std::uint16_t, 0x1c>)},
        {0x2924c80, reinterpret_cast<u64>(&GParamBlend<std::uint8_t, 0x1c>)},
        {0x29257c0, reinterpret_cast<u64>(&GParamBlend<std::int64_t, 0x20>)},
        {0x29262f0, reinterpret_cast<u64>(&GParamBlend<std::int32_t, 0x1c>)},
        {0x2926e50, reinterpret_cast<u64>(&GParamBlend<std::int16_t, 0x1c>)},
        {0x2927980, reinterpret_cast<u64>(&GParamBlend<std::int8_t, 0x1c>)},
    }};
    // All or none: a build whose code differs anywhere keeps the game's nine.
    for (const BlendSite& site : sites) {
        if (std::memcmp(reinterpret_cast<const void*>(ImageBase + site.offset), entry.data(),
                        entry.size())) {
            return 0;
        }
    }
    int installed = 0;
    for (const BlendSite& site : sites) {
        Emitter e;
        e.Bytes({0xff, 0x25, 0x00, 0x00, 0x00, 0x00}); // jmp [rip]
        e.U64(site.host);
        const u64 address = ImageBase + site.offset;
        const u64 stub = PlaceStub(e);
        std::uint32_t rel = 0;
        if (!stub || !Rel32To(address + 5, stub, rel)) {
            continue;
        }
        WriteJumpOverTrap(address, 0xe9, rel);
        ++installed;
    }
    return installed;
}

} // namespace BbGuestHooks
