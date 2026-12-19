// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <utility>

namespace MM3D::MouseLook {

inline std::atomic<bool> enabled{false};
inline std::atomic<float> sensitivity{1.0f};
inline std::atomic<bool> invert_x{false};
inline std::atomic<bool> invert_y{false};
inline std::atomic<bool> captured{false};

inline std::mutex delta_mutex;
inline float pending_dx{0.0f};
inline float pending_dy{0.0f};
inline float smoothed_x{0.0f};
inline float smoothed_y{0.0f};

inline void Reset() noexcept {
    std::scoped_lock lock{delta_mutex};
    pending_dx = 0.0f;
    pending_dy = 0.0f;
    smoothed_x = 0.0f;
    smoothed_y = 0.0f;
}

inline void SetCaptured(bool active) noexcept {
    if (captured.exchange(active, std::memory_order_relaxed) != active && !active) {
        Reset();
    }
}

inline void Apply(bool on, float sens, bool inv_x, bool inv_y) noexcept {
    enabled.store(on, std::memory_order_relaxed);
    sensitivity.store(std::clamp(sens, 0.25f, 4.0f), std::memory_order_relaxed);
    invert_x.store(inv_x, std::memory_order_relaxed);
    invert_y.store(inv_y, std::memory_order_relaxed);
    if (!on) {
        SetCaptured(false);
    }
}

inline void AddDelta(float dx, float dy) noexcept {
    if (!enabled.load(std::memory_order_relaxed) || !captured.load(std::memory_order_relaxed)) {
        return;
    }
    if (!std::isfinite(dx) || !std::isfinite(dy)) {
        return;
    }
    std::scoped_lock lock{delta_mutex};
    pending_dx = std::clamp(pending_dx + dx, -512.0f, 512.0f);
    pending_dy = std::clamp(pending_dy + dy, -512.0f, 512.0f);
}

// Consumes accumulated relative mouse motion and converts it to a normalized
// C-stick deflection in [-1, 1] for third-person camera orbit and first-person
// aiming. Decays rapidly when the mouse stops so look movement feels crisp.
inline std::pair<float, float> SampleCStick() noexcept {
    if (!enabled.load(std::memory_order_relaxed) || !captured.load(std::memory_order_relaxed)) {
        return {0.0f, 0.0f};
    }
    const float sens = sensitivity.load(std::memory_order_relaxed);
    // ~14 px per poll at 1.0x sensitivity reaches full C-stick deflection.
    constexpr float kPixelsForFullDeflection = 14.0f;
    float dx = 0.0f;
    float dy = 0.0f;
    {
        std::scoped_lock lock{delta_mutex};
        dx = pending_dx;
        dy = pending_dy;
        pending_dx = 0.0f;
        pending_dy = 0.0f;
        const float raw_x = std::clamp((dx * sens) / kPixelsForFullDeflection, -1.0f, 1.0f);
        // Qt screen Y grows downward; 3DS C-stick +Y is up.
        const float raw_y = std::clamp((-dy * sens) / kPixelsForFullDeflection, -1.0f, 1.0f);
        smoothed_x = (std::abs(raw_x) > 0.001f) ? raw_x : (smoothed_x * 0.35f);
        smoothed_y = (std::abs(raw_y) > 0.001f) ? raw_y : (smoothed_y * 0.35f);
        if (std::abs(smoothed_x) < 0.01f) smoothed_x = 0.0f;
        if (std::abs(smoothed_y) < 0.01f) smoothed_y = 0.0f;
        dx = smoothed_x;
        dy = smoothed_y;
    }
    if (invert_x.load(std::memory_order_relaxed)) dx = -dx;
    if (invert_y.load(std::memory_order_relaxed)) dy = -dy;
    return {std::clamp(dx, -1.0f, 1.0f), std::clamp(dy, -1.0f, 1.0f)};
}

} // namespace MM3D::MouseLook
