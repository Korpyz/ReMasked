// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <atomic>
#include "common/param_package.h"
#include "common/settings.h"

namespace MM3D::DesktopMotion {
enum Source { Automatic, Profile, Off };
inline std::atomic<int> source{Automatic};
inline std::atomic<float> sensitivity{1.0f};
inline std::atomic<bool> invert_x{false}, invert_y{false}, reload{false};
inline void Apply(int selection, float scale, bool x, bool y) {
    sensitivity = scale;
    invert_x = x;
    invert_y = y;
    if (source.exchange(selection) != selection)
        reload = true;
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
}
