// Copyright 2026 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <atomic>
#include <memory>
#include <span>
#include <string>
#include <vector>
#include "common/common_types.h"
#include "core/frontend/input.h"
#include "handheld/handheld.h"

namespace Core {

class System;

/**
 * Runs a game of a console from before the 3DS in the place of the processors of the 3DS. The rest
 * of the emulated 3DS stays around the game: its screens show the picture, its speakers play the
 * sound, and its buttons and its touch screen control the game. This way all frontends, renderers
 * and settings work without knowing about the other consoles.
 */
class HandheldSession {
public:
    /**
     * Turns on a console with a game in it.
     * @param rom_path The path of the game, to look for a save next to it.
     * @param name The name of the game, for the file of its save.
     * @param result Receives the reason why this returns null.
     */
    static std::unique_ptr<HandheldSession> Create(System& system, Handheld::Console console,
                                                   Handheld::Rom rom, const std::string& rom_path,
                                                   const std::string& name,
                                                   Handheld::LoadResult& result);

    ~HandheldSession();

    /// Runs one frame of the game, and shows it. Returns false once the console is off.
    bool RunFrame();

    /// Applies changes of the settings for the controls, before the next frame.
    void ReloadInputDevices() {
        is_input_reload_pending = true;
    }

    std::vector<u8> SaveState() const;
    bool LoadState(std::span<const u8> state);

    Handheld::Console GetConsole() const {
        return core->GetConsole();
    }

private:
    HandheldSession(System& system, std::unique_ptr<Handheld::Core> core, std::string save_path);

    Handheld::Input ReadInput();
    void PresentFrame();
    void PresentAudio();
    void AdvanceTime(const Handheld::Duration& duration);
    void WriteSave(bool force);

    System& system;
    std::unique_ptr<Handheld::Core> core;
    std::string save_path;

    std::atomic<bool> is_input_reload_pending = true;
    std::unique_ptr<Input::ButtonDevice> blow_button;
    std::unique_ptr<Input::ButtonDevice> lid_button;

    /// The part of a tick that was left over when the last frame was converted to ticks.
    u64 tick_remainder = 0;
    std::vector<u32> column;
};

} // namespace Core
