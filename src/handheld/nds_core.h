// Copyright 2026 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include "handheld/handheld.h"

namespace Handheld {

std::unique_ptr<Core> CreateNdsCore(Rom rom, std::vector<std::uint8_t> save, const Config& config,
                                    LoadResult& result);

} // namespace Handheld
