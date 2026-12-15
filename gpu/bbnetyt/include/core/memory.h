// SPDX-FileCopyrightText: Copyright 2026 bbport contributors
// SPDX-License-Identifier: GPL-2.0-or-later
// bbport (Yharnam Together co-op module): shadPS4's MemoryManager as the co-op code asks it (is
// this address a guest one, which protection has the mapping holding it, has the mapping table
// changed). Yharnam Together's gpu/bbcoop/memory.cpp (vendor/) implements it, over the runtime's
// runtime_memory_protection and runtime_memory_generation; same declarations as its port's
// bbport/gpu/shim/core/memory.h, without the video core's part.
#pragma once
#include <cstdint>

#include "common/enum.h"
#include "common/singleton.h"
#include "common/types.h"

namespace Core {

enum class MemoryProt : u32 {
    NoAccess = 0,
    CpuRead = 1,
    CpuWrite = 2,
    CpuReadWrite = 3,
    CpuExec = 4,
    GpuRead = 16,
    GpuWrite = 32,
    GpuReadWrite = 48,
};
DECLARE_ENUM_FLAG_OPERATORS(MemoryProt)

class MemoryManager {
public:
    /// Whether an address can be a guest one (the PS4's 40-bit range).
    bool IsValidMapping(VAddr virtual_addr, u64 size = 0);
    /// 0 and the mapping holding addr (guest: in the runtime's table or the game's image), or -1.
    s32 QueryProtection(VAddr addr, void** start, void** end, u32* prot, bool* guest = nullptr);
    /// The mapping table's generation, odd while it changes.
    u64 MappingGeneration() const;
};
using Memory = Common::Singleton<MemoryManager>;

/// An ELF segment of the game's image (gpu/bbcoop/memory.cpp).
void NoteImageSegment(uintptr_t start, u64 size, unsigned flags);

} // namespace Core
