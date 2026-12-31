// Copyright 2026 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <array>
#include "common/common_types.h"
#include "common/swap.h"
#include "core/loader/smdh.h"
#include "handheld/handheld.h"

namespace Core {

/// The icon of a DS game, 32x32 pixels in tiles of 8x8.
struct NdsIcon {
    /// Two pixels per byte, the left one in the lower half.
    std::array<u8, 0x200> pixels;
    /// The first color is transparent.
    std::array<u16_le, 16> palette;
};
static_assert(sizeof(NdsIcon) == 0x220);

/// Converts the icon of a DS game to the icons of a 3DS one.
void DrawIcon(Loader::SMDH& smdh, const NdsIcon& icon);

/// Draws a picture of the console as the icon, for a game that has none.
void DrawIcon(Loader::SMDH& smdh, Handheld::Console console);

} // namespace Core
