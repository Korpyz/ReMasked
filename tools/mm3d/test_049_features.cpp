// SPDX-License-Identifier: GPL-2.0-or-later
#include <cassert>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <vector>

#include "mm3d/memory_policy.h"
#include "mm3d/mouse_look.h"
#include "mm3d/translation_pack.h"

namespace fs = std::filesystem;

static void TestMemoryPolicy() {
    using namespace MM3D::MemoryPolicy;

    SetLowRamMode(false);
    assert(!LowRamMode());
#ifdef ANDROID
    assert(UploadBufferBytes() == 128ull * 1024 * 1024);
    assert(StreamBufferBytes() == 32ull * 1024 * 1024);
    assert(VmaLargeHeapBlockBytes() == 32ull * 1024 * 1024);
    assert(ImageMemoryBlockBytes() == 64ull * 1024 * 1024);
    assert(MaxCustomTextureDimension() == 0);
    assert(AllowHighResPause(true));
    assert(!AllowHighResPause(false));
#else
    assert(UploadBufferBytes() == 512ull * 1024 * 1024);
    assert(StreamBufferBytes() == 64ull * 1024 * 1024);
    assert(VmaLargeHeapBlockBytes() == 0);
    assert(ImageMemoryBlockBytes() == 64ull * 1024 * 1024);
    assert(MaxCustomTextureDimension() == 0);
    assert(AllowHighResPause(true));
#endif

    SetLowRamMode(true);
    assert(LowRamMode());
#ifdef ANDROID
    assert(UploadBufferBytes() == 64ull * 1024 * 1024);
    assert(StreamBufferBytes() == 16ull * 1024 * 1024);
    assert(VmaLargeHeapBlockBytes() == 16ull * 1024 * 1024);
    assert(ImageMemoryBlockBytes() == 32ull * 1024 * 1024);
#else
    assert(UploadBufferBytes() == 128ull * 1024 * 1024);
    assert(StreamBufferBytes() == 32ull * 1024 * 1024);
    assert(VmaLargeHeapBlockBytes() == 32ull * 1024 * 1024);
    assert(ImageMemoryBlockBytes() == 64ull * 1024 * 1024);
#endif
    assert(MaxCustomTextureDimension() == 2048);
    assert(!AllowHighResPause(true));
    assert(!AllowHighResPause(false));

    // Downscale RGBA8 4x2 -> 2x1
    std::vector<std::uint8_t> pixels(4 * 2 * 4);
    for (std::size_t i = 0; i < pixels.size(); i += 4) {
        pixels[i + 0] = 100;
        pixels[i + 1] = 150;
        pixels[i + 2] = 200;
        pixels[i + 3] = 255;
    }
    std::uint32_t w = 4, h = 2;
    assert(DownscaleRgba8ToMaxDimension(pixels, w, h, 2));
    assert(w == 2 && h == 1);
    assert(pixels.size() == 2 * 1 * 4);
    assert(pixels[0] == 100 && pixels[1] == 150 && pixels[2] == 200 && pixels[3] == 255);
    assert(!DownscaleRgba8ToMaxDimension(pixels, w, h, 2));

    SetLowRamMode(false);
}

static void TestMouseLook() {
    using namespace MM3D::MouseLook;

    Apply(false, 1.0f, false, false);
    SetCaptured(true);
    AddDelta(14.0f, -14.0f);
    auto [x0, y0] = SampleCStick();
    assert(x0 == 0.0f && y0 == 0.0f);

    Apply(true, 1.0f, false, false);
    SetCaptured(true);
    AddDelta(14.0f, -14.0f); // +X right, -Y up in Qt -> (+1, +1) on C-stick
    auto [x1, y1] = SampleCStick();
    assert(std::abs(x1 - 1.0f) < 1e-4f);
    assert(std::abs(y1 - 1.0f) < 1e-4f);

    // Idle sample decays rapidly toward 0
    auto [x2, y2] = SampleCStick();
    assert(x2 > 0.0f && x2 < 0.4f);
    assert(y2 > 0.0f && y2 < 0.4f);
    for (int i = 0; i < 8; ++i) {
        SampleCStick();
    }
    auto [x3, y3] = SampleCStick();
    assert(x3 == 0.0f && y3 == 0.0f);

    // Inversion + NaN guard
    Apply(true, 2.0f, true, true);
    AddDelta(std::numeric_limits<float>::quiet_NaN(), 7.0f);
    AddDelta(7.0f, 7.0f); // sens 2.0 -> raw_x = +1 -> invert_x => -1; raw_y = -1 -> invert_y => +1
    auto [x4, y4] = SampleCStick();
    assert(std::abs(x4 + 1.0f) < 1e-4f);
    assert(std::abs(y4 - 1.0f) < 1e-4f);

    // Releasing capture clears state
    SetCaptured(false);
    auto [x5, y5] = SampleCStick();
    assert(x5 == 0.0f && y5 == 0.0f);
    Apply(false, 1.0f, false, false);
}

static void TestTranslationPack() {
    using namespace MM3D::TranslationPack;

    // Protected layout checks (case-insensitive)
    assert(IsProtectedLayoutPath("layout/Joker.Main.Play.gar"));
    assert(IsProtectedLayoutPath("LAYOUT/JOKER.MFPJ"));
    assert(IsProtectedLayoutPath("layout/joker.main.new.gar"));
    assert(!IsProtectedLayoutPath("layout/OtherScreen.gar"));
    assert(!IsProtectedLayoutPath("message/us/use.gmsg"));

    // Normalization checks
    assert(NormalizeRelativePath("romfs/message/us/use.gmsg") == "message/us/use.gmsg");
    assert(NormalizeRelativePath("0004000000125500/romfs/font/main.bcfnt") == "font/main.bcfnt");
    assert(NormalizeRelativePath("pt-br/message/us/use.gmsg") == "message/us/use.gmsg");
    assert(NormalizeRelativePath("message\\us\\use.gmsg") == "message/us/use.gmsg");
    assert(!NormalizeRelativePath("romfs/../secret.txt").has_value());
    assert(!NormalizeRelativePath("__MACOSX/romfs/message/us/use.gmsg").has_value());
    assert(!NormalizeRelativePath("README.txt").has_value());
    assert(!NormalizeRelativePath("C:/romfs/message/us/use.gmsg").has_value());

    // End-to-end install / protect / remove in temp dir
    const fs::path tmp = fs::temp_directory_path() / "remasked_test_049_translations";
    std::error_code ec;
    fs::remove_all(tmp, ec);
    const fs::path src = tmp / "PT-BR-Pack";
    const fs::path load = tmp / "load";
    fs::create_directories(src / "romfs/message/us");
    fs::create_directories(src / "romfs/layout");
    {
        std::ofstream(src / "romfs/message/us/use.gmsg") << "translated";
        std::ofstream(src / "romfs/layout/Joker.Main.Play.gar") << "should_not_copy";
        std::ofstream(src / "romfs/layout/CustomTitle.gar") << "allowed_layout";
        std::ofstream(src / "README.txt") << "ignored";
    }

    assert(!HasActiveFiles(load));
    const auto res = InstallFromDirectory(src, load);
    assert(res.ok);
    assert(res.copied_files == 2);
    assert(res.skipped_protected == 1);
    assert(HasActiveFiles(load));
    assert(fs::exists(load / kActiveSubdir / "message/us/use.gmsg"));
    assert(fs::exists(load / kActiveSubdir / "layout/CustomTitle.gar"));
    assert(!fs::exists(load / kActiveSubdir / "layout/Joker.Main.Play.gar"));
    const std::string desc = ActiveDescription(load);
    assert(desc.find("PT-BR-Pack") != std::string::npos);
    assert(desc.find("1 ReMasked HUD layout(s) preserved") != std::string::npos);

    assert(RemoveActive(load));
    assert(!HasActiveFiles(load));
    fs::remove_all(tmp, ec);
}

int main() {
    TestMemoryPolicy();
    TestMouseLook();
    TestTranslationPack();
    std::cout << "All 0.4.9 feature unit tests passed!\n";
    return 0;
}
