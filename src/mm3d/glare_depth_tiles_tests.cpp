// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include "mm3d/glare_depth.h"
#include "mm3d/glare_depth_tiles.h"

namespace {
void Check(bool ok, const char* message) {
    if (!ok)
        throw std::runtime_error(message);
}
} // namespace

int main() {
    MM3D::GlareDepthTiles cache;
    int fetches = 0;
    std::uint32_t seed = 0x10203040;
    auto fill = [&](std::uint32_t base, auto& bytes) {
        ++fetches;
        for (std::size_t i = 0; i < bytes.size(); i += 4) {
            const std::uint32_t v = seed ^ (base + static_cast<std::uint32_t>(i));
            bytes[i] = static_cast<std::uint8_t>(v);
            bytes[i + 1] = static_cast<std::uint8_t>(v >> 8);
            bytes[i + 2] = static_cast<std::uint8_t>(v >> 16);
            bytes[i + 3] = static_cast<std::uint8_t>(v >> 24);
        }
    };

    const std::uint32_t a = cache.Read(0x1f000100, 1000, fill);
    const std::uint32_t b = cache.Read(0x1f0001fc, 5000, fill);
    Check(fetches == 1, "same tile within one 120 Hz frame reuses one fetch");
    Check(a == (seed ^ 0x1f000100u) && b == (seed ^ 0x1f0001fcu), "little-endian words decoded accurately");

    // Neighbouring tiles across a 3x3 sample should all fit in the 4-tile ring.
    Check(cache.Read(0x1f000200, 5000, fill) == (seed ^ 0x1f000200u), "second tile read");
    Check(cache.Read(0x1f000300, 5000, fill) == (seed ^ 0x1f000300u), "third tile read");
    Check(cache.Read(0x1f000400, 5000, fill) == (seed ^ 0x1f000400u), "fourth tile read");
    Check(fetches == 4, "four distinct tiles fetched once each");
    Check(cache.Read(0x1f000104, 8000, fill) == (seed ^ 0x1f000104u) && fetches == 4,
          "all four cached tiles stay resident within one frame");

    // Moving past one 120 Hz frame (8333 us) refreshes the tile.
    seed = 0x55667788;
    const std::uint32_t fresh = cache.Read(0x1f000100, 1000 + 8333, fill);
    Check(fetches == 5 && fresh == (seed ^ 0x1f000100u), "expired tile refetches after one 120 Hz frame");

    // Asynchronous glare depth mailbox tests (used on Android RF & iOS/tvOS).
    auto& mb = MM3D::GlareDepth::mailbox;
    mb.Reset();
    Check(!mb.Read(0x185aa86c).has_value(), "cold mailbox returns empty and records request");
    Check(!mb.Read(0x185aa870).has_value(), "second read in same tile deduplicates request");
    const auto req = mb.Advance();
    Check(req.count == 1 && req.bases[0] == 0x185aa800u, "Advance yields deduplicated tile base");

    MM3D::GlareDepth::Tile tile{};
    tile[0x6c] = 0x78;
    tile[0x6d] = 0x56;
    tile[0x6e] = 0x34;
    tile[0x6f] = 0x12;
    mb.Publish(0x185aa800u, tile, 1);
    const auto hit = mb.Read(0x185aa86c);
    Check(hit.has_value() && *hit == 0x12345678u, "published async tile is returned immediately");

    // Older publication does not overwrite a newer tile.
    MM3D::GlareDepth::Tile stale_tile{};
    mb.Publish(0x185aa800u, stale_tile, 2);
    Check(*mb.Read(0x185aa86c) == 0x12345678u, "older completion does not overwrite newer tile");

    // Tile expires after more than MaxAge frames.
    for (u64 i = 0; i <= MM3D::GlareDepth::MaxAge; ++i) {
        mb.Advance();
    }
    Check(!mb.Read(0x185aa86c).has_value(), "tile expires after >MaxAge frames");
    mb.Reset();

    std::cout << "GlareDepthTiles & GlareDepth mailbox tests passed.\n";
    return 0;
}
