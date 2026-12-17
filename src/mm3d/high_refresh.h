// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace MM3D {
// Sampled only at ROM boot, after Android has selected a compatible display mode.
void RequestHighRefresh(bool enabled);
}
