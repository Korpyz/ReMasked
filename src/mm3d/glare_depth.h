// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <algorithm>
#include <array>
#include <cstring>
#include <mutex>
#include <optional>
#include "common/common_types.h"

namespace MM3D::GlareDepth {

// A query can span four 8x8 tiles. Keep completed tiles separate from the
// game's VRAM so only the verified visibility instruction sees a delayed sample.
constexpr u32 TileBytes = 256;
constexpr size_t Capacity = 32;
constexpr u64 MaxAge = 12;
using Tile = std::array<u8, TileBytes>;
struct Entry {
    u32 base{};
    u64 frame{};
    Tile data{};
};
struct Requests {
    std::array<u32, Capacity> bases{};
    size_t count{};
};
inline struct Mailbox {
    std::mutex lock;
    Requests requests;
    std::array<Entry, Capacity> ready{};
    u64 frame{};
    void Reset() {
        std::scoped_lock guard{lock};
        ready = {};
        requests = {};
        frame = 0;
    }
    std::optional<u32> Read(u32 address) {
        const u32 base = address & ~(TileBytes - 1);
        std::scoped_lock guard{lock};
        auto end = requests.bases.begin() + requests.count;
        if (requests.count < Capacity && std::find(requests.bases.begin(), end, base) == end) {
            requests.bases[requests.count++] = base;
        }
        for (const auto& entry : ready) {
            if (entry.base == base && frame >= entry.frame && frame - entry.frame <= MaxAge) {
                u32 value;
                std::memcpy(&value, entry.data.data() + (address - base), sizeof(value));
                return value;
            }
        }
        return {};
    }
    Requests Advance() {
        std::scoped_lock guard{lock};
        ++frame;
        auto next = requests;
        requests.count = 0;
        return next;
    }
    void Publish(u32 base, const Tile& data, u64 age) {
        std::scoped_lock guard{lock};
        auto entry = std::find_if(ready.begin(), ready.end(), [base](auto& e){return e.base == base;});
        if (entry == ready.end()) {
            entry = std::min_element(ready.begin(), ready.end(), [](auto& a, auto& b){return a.frame < b.frame;});
        }
        if (age > frame) return;
        const u64 stamp = frame - age;
        if (entry->base == base && entry->frame > stamp) return;
        *entry = {base, stamp, data};
    }
} mailbox;
}
