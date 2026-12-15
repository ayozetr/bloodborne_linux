// SPDX-FileCopyrightText: Copyright 2026 bbport contributors
// SPDX-License-Identifier: GPL-2.0-or-later
// bbport (Yharnam Together co-op module): the GPU library's log (gpu/common/logging/log.h) with the
// two macros Yharnam Together's port adds to it (bbport/gpu/shim/common/logging/log.h there).
#pragma once
#include_next "common/logging/log.h"

// A notice: a line worth keeping in a production build's log (theirs: warning there, info else).
#ifndef LOG_NOTICE
#define LOG_NOTICE(log_class, ...) LOG_INFO(log_class, __VA_ARGS__)
#endif
// Whether info lines go anywhere: work done only to log is skipped when they do not.
#ifndef LOG_INFO_ON
#define LOG_INFO_ON() ::Common::Log::ShouldLog(::Common::Log::Level::info)
#endif
