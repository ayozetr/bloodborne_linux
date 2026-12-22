// SPDX-FileCopyrightText: Copyright 2026 bbport contributors
// SPDX-License-Identifier: GPL-2.0-or-later
// Whether one image's levels and layers hold another's (gpu/textures/types.h).
//
// The texture cache compared SubresourceExtent with its defaulted operator<=>, which is
// lexicographic: an image of 5 levels and 1 layer counted as larger than a render target of 1
// level and 6 layers, so the one could stand in for the other, or be "expanded" into an image
// without the other's layers. Covers and Union compare per component. Found by
// lapothecary/bloodborne-pc-vulkan (643829ce, a crash after 15-20 minutes of area changes).
#include "textures/types.h"

#include <cassert>
#include <cstdio>

using VideoCore::SubresourceExtent;

int main() {
    const SubresourceExtent mipped{5, 1}, cube{1, 6}, both{5, 6}, one{1, 1};

    // What the lexicographic comparison said: the mipmapped image above the cube.
    assert(mipped > cube);
    // Neither holds the other.
    assert(!mipped.Covers(cube));
    assert(!cube.Covers(mipped));
    // Equal and larger ones do.
    assert(mipped.Covers(mipped));
    assert(both.Covers(mipped) && both.Covers(cube) && both.Covers(one));
    assert(!one.Covers(mipped) && !one.Covers(cube));
    // The union holds both, and is the smallest that does.
    const SubresourceExtent u = SubresourceExtent::Union(mipped, cube);
    assert(u.levels == 5 && u.layers == 6);
    assert(u.Covers(mipped) && u.Covers(cube));
    assert(SubresourceExtent::Union(one, mipped).levels == 5);
    assert(SubresourceExtent::Union(one, mipped).layers == 1);
    std::puts("subresource-extent-test: passed");
    return 0;
}
