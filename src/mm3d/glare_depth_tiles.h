// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

namespace MM3D {

// The 3x3 glare test can straddle four tiles. All samples come from the guest
// depth buffer and expire within one emulated 120 Hz frame.
class GlareDepthTiles {
    struct Tile {
        std::array<std::uint8_t, 256> bytes{};
        std::uint32_t base{};
        std::int64_t time_us{};
    };
    std::array<Tile, 4> tiles{};
    std::size_t next{};

public:
    template<class ReadBlock>
    std::uint32_t Read(std::uint32_t address, std::int64_t now, ReadBlock read_block) {
        const auto base = address & ~std::uint32_t{255};
        auto tile = std::find_if(tiles.begin(), tiles.end(), [=](const Tile& t) {
            return t.base == base && now >= t.time_us && now - t.time_us < 8333;
        });
        if (tile == tiles.end()) {
            tile = tiles.begin() + next;
            next = (next + 1) % tiles.size();
            read_block(base, tile->bytes);
            tile->base = base;
            tile->time_us = now;
        }
        const auto* p = tile->bytes.data() + (address - base);
        return std::uint32_t{p[0]} | (std::uint32_t{p[1]} << 8) |
               (std::uint32_t{p[2]} << 16) | (std::uint32_t{p[3]} << 24);
    }
};
} // namespace MM3D
