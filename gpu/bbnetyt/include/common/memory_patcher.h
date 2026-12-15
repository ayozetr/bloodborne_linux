// SPDX-FileCopyrightText: Copyright 2026 bbport contributors
// SPDX-License-Identifier: GPL-2.0-or-later
// bbport (Yharnam Together co-op module): what the co-op code reads of shadPS4's memory patcher:
// where the game's image is and which game it is. Yharnam Together's gpu/bbcoop/coop.cpp defines
// them (bbcoop_install sets them). EXPORT stays empty: nothing leaves this module.
#pragma once
#include <cstdint>
#include <string>

#ifndef EXPORT
#define EXPORT
#endif

namespace MemoryPatcher {
extern EXPORT uintptr_t g_eboot_address;
extern uint64_t g_eboot_image_size;
extern std::string g_game_serial;
} // namespace MemoryPatcher
