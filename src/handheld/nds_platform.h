// Copyright 2026 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <cstdint>
#include "handheld/handheld.h"

namespace Handheld {

/// What melonDS asks to the program that it is in. A console gets the pointer to this as its user
/// data.
class NdsHost {
public:
    virtual ~NdsHost() = default;

    /// Called when the game wrote to the save memory of the cartridge.
    virtual void OnSaveWritten() = 0;

    /// Fills a buffer with what the microphone hears, at 47.6 kHz.
    virtual void ReadMicrophone(std::int16_t* samples, std::size_t count) = 0;
};

/// melonDS has one log for the whole program.
void SetNdsLog(LogCallback callback);

} // namespace Handheld
