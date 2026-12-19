// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <cstdint>

namespace MM3D {

struct TVTextureBudget {
    std::uint64_t decoded_mib;
    std::uint64_t resident_mib;
    unsigned idle_frames;
    unsigned uploads_per_frame;
    bool pause_decoding;
};

constexpr TVTextureBudget TextureBudgetForTV(std::uint64_t footprint_mib,
                                             std::uint64_t available_mib) {
    if (footprint_mib >= 1920 || available_mib < 128)
        return {16, 128, 4, 1, true};
    if (footprint_mib >= 1792 || available_mib < 256)
        return {16, 128, 4, 1, false};
    if (footprint_mib >= 1536 || available_mib < 512)
        return {32, 192, 12, 1, false};
    return {96, 256, 45, 2, false};
}

constexpr TVTextureBudget TextureBudgetForIOS(std::uint64_t footprint_mib,
                                              std::uint64_t available_mib) {
    if (available_mib < 128)
        return {16, 128, 4, 1, true};
    if (available_mib < 256)
        return {16, 128, 4, 1, false};
    if (available_mib < 512)
        return {32, 192, 12, 1, false};
    if (available_mib < 1024 || footprint_mib >= 2048)
        return {96, 320, 30, 2, false};
    return {192, 512, 90, 4, false};
}

constexpr TVTextureBudget TextureBudgetForApple(std::uint64_t footprint_mib,
                                                std::uint64_t available_mib) {
#if defined(__ENVIRONMENT_TV_OS_VERSION_MIN_REQUIRED__)
    return TextureBudgetForTV(footprint_mib, available_mib);
#else
    return TextureBudgetForIOS(footprint_mib, available_mib);
#endif
}

} // namespace MM3D
