// SPDX-FileCopyrightText: Copyright 2026 bbport contributors
// SPDX-License-Identifier: GPL-2.0-or-later
// bbport textures: the small types of the texture cache.
#pragma once

#include <compare>

#include "common/slot_vector.h"
#include "common/types.h"

namespace VideoCore {

using ImageId = Common::SlotId;
using ImageViewId = Common::SlotId;

struct Extent2D {
    u32 width;
    u32 height;

    bool operator==(const Extent2D&) const = default;
};

struct Extent3D {
    u32 width;
    u32 height;
    u32 depth;

    bool operator==(const Extent3D&) const = default;
};

/// The first mip level and array layer of a part of an image.
struct SubresourceBase {
    u32 level = 0;
    u32 layer = 0;

    auto operator<=>(const SubresourceBase&) const = default;
};

/// How many mip levels and array layers.
struct SubresourceExtent {
    u32 levels = 1;
    u32 layers = 1;

    // bbport (Linux fork): the comparison below is lexicographic, (5 levels, 1 layer) above (1, 6),
    // so it cannot tell whether one extent holds another; these do it per component.
    [[nodiscard]] constexpr bool Covers(const SubresourceExtent& other) const noexcept {
        return levels >= other.levels && layers >= other.layers;
    }
    [[nodiscard]] static constexpr SubresourceExtent Union(const SubresourceExtent& a,
                                                           const SubresourceExtent& b) noexcept {
        return {a.levels > b.levels ? a.levels : b.levels,
                a.layers > b.layers ? a.layers : b.layers};
    }

    auto operator<=>(const SubresourceExtent&) const = default;
};

struct SubresourceRange {
    SubresourceBase base;
    SubresourceExtent extent;

    auto operator<=>(const SubresourceRange&) const = default;
};

} // namespace VideoCore
