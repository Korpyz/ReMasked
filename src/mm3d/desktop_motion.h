// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <atomic>
#include "common/param_package.h"
#include "common/settings.h"
#include "common/vector_math.h"
#include "mm3d/gyro_filter.h"

namespace MM3D::DesktopMotion {
enum Source { Automatic, Profile, Off };
inline std::atomic<int> source{Automatic};
inline std::atomic<float> sensitivity_x{1.0f};
inline std::atomic<float> sensitivity_y{1.0f};
inline std::atomic<float> deadzone_dps{2.0f};
inline std::atomic<bool> invert_x{false}, invert_y{false}, auto_zero{true}, reload{false};
inline GyroFilter::Conditioner conditioner;

inline void Apply(int selection, float scale_x, float scale_y, int deadzone_percent,
                  bool x, bool y, bool enable_auto_zero) {
    sensitivity_x = std::clamp(scale_x, 0.25f, 4.0f);
    sensitivity_y = std::clamp(scale_y, 0.25f, 4.0f);
    deadzone_dps = GyroFilter::DeadzonePercentToDps(deadzone_percent);
    invert_x = x;
    invert_y = y;
    auto_zero = enable_auto_zero;
    if (source.exchange(selection) != selection) {
        conditioner.ResetAutoBias();
        reload = true;
    }
}

inline void Apply(int selection, float scale, bool x, bool y) {
    Apply(selection, scale, scale, 10, x, y, true);
}

inline void RequestCalibration() {
    conditioner.RequestCalibration();
}

inline GyroFilter::CalibrationState CalibrationState() {
    return conditioner.GetCalibrationState();
}

inline Common::Vec3<float> Filter(Common::Vec3<float> raw_dps, float dt_s = 0.005f) {
    const GyroFilter::Config cfg{
        .sensitivity_x = sensitivity_x.load(std::memory_order_relaxed),
        .sensitivity_y = sensitivity_y.load(std::memory_order_relaxed),
        .deadzone_dps = deadzone_dps.load(std::memory_order_relaxed),
        .invert_x = invert_x.load(std::memory_order_relaxed),
        .invert_y = invert_y.load(std::memory_order_relaxed),
        .auto_zero = auto_zero.load(std::memory_order_relaxed),
    };
    const auto out = conditioner.Process({raw_dps.x, raw_dps.y, raw_dps.z}, cfg, dt_s);
    return {out[0], out[1], out[2]};
}

inline std::string Binding(const ::Settings::InputProfile& profile) {
    if (source == Off)
        return "engine:null";
    const Common::ParamPackage saved(profile.motion_device);
    if (source == Profile || saved.Get("engine", "") != "motion_emu")
        return profile.motion_device;
    const Common::ParamPackage stick(profile.analogs[::Settings::NativeAnalog::CirclePad]);
    if (stick.Get("engine", "") != "sdl" || stick.Get("api", "") != "controller")
        return profile.motion_device;
    Common::ParamPackage pad{{"engine", "sdl"}};
    pad.Set("guid", stick.Get("guid", ""));
    pad.Set("port", stick.Get("port", 0));
    return pad.Serialize();
}
} // namespace MM3D::DesktopMotion
