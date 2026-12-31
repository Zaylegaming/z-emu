// Copyright 2026 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <bit>
#include <cstring>
#include "handheld/gba_core.h"
#include "handheld/handheld.h"
#include "handheld/nds_core.h"

namespace Handheld {

Rom::Rom(std::size_t size_) : size{size_}, padded_size{std::bit_ceil(size_)} {
    data = std::make_unique_for_overwrite<std::uint8_t[]>(padded_size);
    std::memset(data.get() + size, 0xFF, padded_size - size);
}

std::unique_ptr<Core> CreateCore(Console console, Rom rom, std::vector<std::uint8_t> save,
                                 const Config& config, LoadResult& result) {
    switch (console) {
    case Console::GBA:
        return CreateGbaCore(std::move(rom), std::move(save), config, result);
    case Console::NDS:
        return CreateNdsCore(std::move(rom), std::move(save), config, result);
    }
    result = LoadResult::ErrorUnsupported;
    return nullptr;
}

} // namespace Handheld
