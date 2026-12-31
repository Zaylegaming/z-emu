// Copyright 2026 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <mgba-util/vfs.h>
#include <mgba/core/blip_buf.h>
#include <mgba/core/config.h>
#include <mgba/core/core.h>
#include <mgba/core/log.h>
#include <mgba/gba/core.h>
#include <mgba/internal/gba/gba.h>
#include "handheld/gba_core.h"

namespace Handheld {

namespace {

constexpr std::uint32_t ScreenWidth = 240;
constexpr std::uint32_t ScreenHeight = 160;
constexpr std::uint32_t GbaKeys = 0x3FF;

static_assert(sizeof(color_t) == sizeof(std::uint32_t));

/// mGBA has one logger for the whole program.
std::mutex log_mutex;
LogCallback log_callback;

void Log(mLogger*, int category, mLogLevel level, const char* format, va_list args) {
    if (level & (mLOG_STUB | mLOG_DEBUG | mLOG_INFO)) {
        return;
    }
    std::array<char, 512> text;
    std::vsnprintf(text.data(), text.size(), format, args);
    const char* name = mLogCategoryName(category);
    const std::string message = std::string{name ? name : "GBA"} + ": " + text.data();

    std::scoped_lock lock{log_mutex};
    if (log_callback) {
        log_callback(level & mLOG_GAME_ERROR ? LogLevel::Debug
                     : level & mLOG_WARN     ? LogLevel::Warning
                                             : LogLevel::Error,
                     message);
    }
}

void SetLog(LogCallback callback) {
    static mLogger logger{Log, nullptr};
    mLogSetDefaultLogger(&logger);
    std::scoped_lock lock{log_mutex};
    log_callback = std::move(callback);
}

class GbaCore final : public Core {
public:
    ~GbaCore() override {
        if (core) {
            // This closes the files of the game and of its save.
            core->unloadROM(core);
            mCoreConfigDeinit(&core->config);
            core->deinit(core);
        }
        SetLog({});
    }

    LoadResult Load(Rom rom_, std::vector<std::uint8_t> save, const Config& config) {
        SetLog(config.log);
        rom = std::move(rom_);

        core = GBACoreCreate();
        if (!core) {
            return LoadResult::ErrorInvalid;
        }
        core->init(core);
        mCoreInitConfig(core, nullptr);

        mCoreOptions options{};
        options.useBios = true;
        options.skipBios = config.gba_bios.empty();
        options.volume = 0x100;
        mCoreConfigLoadDefaults(&core->config, &options);
        mCoreConfigSetDefaultValue(&core->config, "idleOptimization", "remove");
        mCoreLoadConfig(core);

        core->setVideoBuffer(core, pixels.data(), ScreenWidth);
        core->setAudioBufferSize(core, 0x2000);
        for (int channel = 0; channel < 2; channel++) {
            blip_set_rates(core->getAudioChannel(core, channel), core->frequency(core),
                           config.sample_rate);
        }

        VFile* rom_file = VFileFromMemory(rom.Data(), rom.Size());
        if (!rom_file || !core->loadROM(core, rom_file)) {
            if (rom_file) {
                rom_file->close(rom_file);
            }
            return LoadResult::ErrorInvalid;
        }
        // This file has the size that the game needs, once mGBA knows which one it is.
        save_file = VFileMemChunk(save.empty() ? nullptr : save.data(), save.size());
        core->loadSave(core, save_file);

        if (!config.gba_bios.empty()) {
            bios = config.gba_bios;
            VFile* bios_file = VFileFromMemory(bios.data(), bios.size());
            if (bios_file && !core->loadBIOS(core, bios_file, 0)) {
                bios_file->close(bios_file);
            }
        }
        core->reset(core);
        return LoadResult::Success;
    }

    Console GetConsole() const override {
        return Console::GBA;
    }

    Duration RunFrame(const Input& input) override {
        core->setKeys(core, input.buttons & GbaKeys);

        const bool was_dirty = SaveData().dirty != 0;
        // This counter starts again from zero after a while.
        const auto start = static_cast<std::uint32_t>(mTimingCurrentTime(core->timing));
        core->runFrame(core);
        const auto end = static_cast<std::uint32_t>(mTimingCurrentTime(core->timing));
        // mGBA clears this once the game stopped writing for a while.
        if (was_dirty && SaveData().dirty == 0) {
            save_changed = true;
        }

        blip_t* const left = core->getAudioChannel(core, 0);
        blip_t* const right = core->getAudioChannel(core, 1);
        const int samples = blip_samples_avail(left);
        audio.resize(static_cast<std::size_t>(samples) * 2);
        if (samples > 0) {
            blip_read_samples(left, audio.data(), samples, true);
            blip_read_samples(right, audio.data() + 1, samples, true);
        }
        return {static_cast<std::uint32_t>(end - start),
                static_cast<std::uint64_t>(core->frequency(core))};
    }

    bool IsRunning() const override {
        return true;
    }

    std::size_t GetScreenCount() const override {
        return 1;
    }

    Screen GetScreen(std::size_t) const override {
        return {pixels.data(), ScreenWidth, ScreenHeight, ScreenWidth, true};
    }

    const std::vector<std::int16_t>& GetAudio() const override {
        return audio;
    }

    std::optional<std::vector<std::uint8_t>> TakeSave(bool force) override {
        if (!save_changed && !(force && SaveData().dirty != 0)) {
            return std::nullopt;
        }
        save_changed = false;
        return ReadSave();
    }

    std::vector<std::uint8_t> SaveState() override {
        const std::size_t core_size = core->stateSize(core);
        std::vector<std::uint8_t> state(core_size);
        if (!core->saveState(core, state.data())) {
            return {};
        }
        // The state of mGBA does not have what the game saved.
        const std::vector<std::uint8_t> save = ReadSave();
        state.insert(state.end(), save.begin(), save.end());
        return state;
    }

    bool LoadState(const std::uint8_t* data, std::size_t size) override {
        const std::size_t core_size = core->stateSize(core);
        if (size < core_size || !core->loadState(core, data)) {
            return false;
        }
        if (size > core_size) {
            core->savedataRestore(core, data + core_size, size - core_size, true);
            save_changed = true;
        }
        return true;
    }

private:
    GBASavedata& SaveData() const {
        return static_cast<GBA*>(core->board)->memory.savedata;
    }

    std::vector<std::uint8_t> ReadSave() const {
        std::vector<std::uint8_t> save(static_cast<std::size_t>(save_file->size(save_file)));
        if (!save.empty()) {
            save_file->seek(save_file, 0, SEEK_SET);
            save_file->read(save_file, save.data(), save.size());
        }
        return save;
    }

    mCore* core = nullptr;
    Rom rom;
    std::vector<std::uint8_t> bios;
    /// Belongs to the core, which writes the save directly into its memory.
    VFile* save_file = nullptr;
    bool save_changed = false;
    std::array<color_t, ScreenWidth * ScreenHeight> pixels{};
    std::vector<std::int16_t> audio;
};

} // namespace

std::unique_ptr<Core> CreateGbaCore(Rom rom, std::vector<std::uint8_t> save, const Config& config,
                                    LoadResult& result) {
    auto core = std::make_unique<GbaCore>();
    result = core->Load(std::move(rom), std::move(save), config);
    if (result != LoadResult::Success) {
        return nullptr;
    }
    return core;
}

} // namespace Handheld
