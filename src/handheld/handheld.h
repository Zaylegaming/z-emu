// Copyright 2026 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

/// The consoles from before the 3DS. Each one is run by the emulation core of another project, and
/// this is all that the rest of the program sees of them.
namespace Handheld {

enum class Console {
    GBA,
    NDS,
};

/// The buttons of the consoles, in the order of the key register of the GBA.
enum Button : std::uint32_t {
    ButtonA = 1 << 0,
    ButtonB = 1 << 1,
    ButtonSelect = 1 << 2,
    ButtonStart = 1 << 3,
    ButtonRight = 1 << 4,
    ButtonLeft = 1 << 5,
    ButtonUp = 1 << 6,
    ButtonDown = 1 << 7,
    ButtonR = 1 << 8,
    ButtonL = 1 << 9,
    // On the DS only
    ButtonX = 1 << 10,
    ButtonY = 1 << 11,
};

struct Input {
    /// The buttons held down, as a combination of Button.
    std::uint32_t buttons = 0;
    /// The point of the touch screen that is touched, in pixels of this screen.
    bool touching = false;
    std::uint16_t touch_x = 0;
    std::uint16_t touch_y = 0;
    /// Whether the player blows into the microphone.
    bool blowing = false;
    bool lid_closed = false;
};

/// The picture of a screen, from left to right and then from top to bottom.
struct Screen {
    const std::uint32_t* pixels = nullptr;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    /// The distance between two rows, in pixels.
    std::uint32_t stride = 0;
    /// Whether a pixel is 0x00BBGGRR instead of 0x00RRGGBB.
    bool red_is_low = false;
};

/// The time that passes in the console, as a number of cycles of its clock.
struct Duration {
    std::uint64_t cycles = 0;
    std::uint64_t cycles_per_second = 1;
};

enum class LogLevel {
    Debug,
    Info,
    Warning,
    Error,
};

/// Receives the messages of the emulation cores, from any thread.
using LogCallback = std::function<void(LogLevel level, const std::string& message)>;

/// A game, in a buffer with room for a power of two of bytes, as the cores want it.
class Rom {
public:
    Rom() = default;
    explicit Rom(std::size_t size);

    std::uint8_t* Data() {
        return data.get();
    }
    const std::uint8_t* Data() const {
        return data.get();
    }
    std::size_t Size() const {
        return size;
    }
    std::size_t PaddedSize() const {
        return padded_size;
    }
    std::unique_ptr<std::uint8_t[]> TakeData() {
        return std::move(data);
    }

private:
    std::unique_ptr<std::uint8_t[]> data;
    std::size_t size = 0;
    std::size_t padded_size = 0;
};

/// The languages of the DS, with the numbers that it gives them.
enum class Language : std::uint8_t {
    Japanese = 0,
    English = 1,
    French = 2,
    German = 3,
    Italian = 4,
    Spanish = 5,
};

struct Config {
    /// The number of audio samples per second that the cores produce.
    std::uint32_t sample_rate = 48000;
    /// Whether the processors of the DS can be recompiled for the one of the host.
    bool use_jit = true;
    /// The BIOS of the consoles. The cores have a replacement for each one that is empty.
    std::vector<std::uint8_t> gba_bios;
    std::vector<std::uint8_t> nds_bios9;
    std::vector<std::uint8_t> nds_bios7;
    /// What the player told the DS about themselves.
    std::u16string user_name;
    Language language = Language::English;
    std::uint8_t birth_month = 1;
    std::uint8_t birth_day = 1;
    LogCallback log;
};

enum class LoadResult {
    Success,
    /// This is not a game of the console.
    ErrorInvalid,
    /// The code of the game is encrypted, and the BIOS that has the keys is missing.
    ErrorEncrypted,
    /// This game does not run on the console that is emulated.
    ErrorUnsupported,
};

/// A console with a game in it.
class Core {
public:
    virtual ~Core() = default;

    virtual Console GetConsole() const = 0;

    /// Runs the console until the next picture is complete, and returns the time that passed in it.
    virtual Duration RunFrame(const Input& input) = 0;

    /// Whether the console is on. A game can turn it off.
    virtual bool IsRunning() const = 0;

    /// Returns a screen, starting from the top one.
    virtual std::size_t GetScreenCount() const = 0;
    virtual Screen GetScreen(std::size_t index) const = 0;

    /// Returns the sound of the last frame. The samples for the left and the right alternate.
    virtual const std::vector<std::int16_t>& GetAudio() const = 0;

    /// Returns what the game saved in the cartridge if this changed since the last call. When the
    /// game may be in the middle of a write, this returns nothing unless `force` is set.
    virtual std::optional<std::vector<std::uint8_t>> TakeSave(bool force) = 0;

    /// Saves and restores the whole console, including what the game saved in the cartridge.
    virtual std::vector<std::uint8_t> SaveState() = 0;
    virtual bool LoadState(const std::uint8_t* data, std::size_t size) = 0;
};

/// Turns on a console with a game and with what this game saved before, if there is anything.
/// @param result Receives the reason why this returns null.
std::unique_ptr<Core> CreateCore(Console console, Rom rom, std::vector<std::uint8_t> save,
                                 const Config& config, LoadResult& result);

} // namespace Handheld
