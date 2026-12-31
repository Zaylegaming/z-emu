// Copyright 2026 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <chrono>
#include <cstring>
#include <ctime>
#include <thread>
#include <Args.h>
#include <GPU3D_Soft.h>
#include <NDS.h>
#include <NDSCart.h>
#include <SPI_Firmware.h>
#include <Savestate.h>
#include "handheld/nds_core.h"
#include "handheld/nds_platform.h"

namespace Handheld {

namespace {

constexpr std::uint32_t ScreenWidth = 256;
constexpr std::uint32_t ScreenHeight = 192;
constexpr std::uint32_t NdsKeys = 0xFFF;

constexpr std::uint64_t ClockRate = 33513982;
constexpr std::uint64_t CyclesPerLine = 355 * 6;

/// A game saves in small pieces. Its save is complete once this many frames passed since the last.
constexpr std::uint32_t FramesUntilSaved = 30;

/// Games with their code encrypted keep it that way in this part of the cartridge.
constexpr std::uint32_t SecureAreaStart = 0x4000;
constexpr std::uint32_t SecureAreaEnd = 0x8000;
/// What decrypted code starts with, in the place of the text that proves that the keys are right.
constexpr std::uint32_t SecureAreaDecrypted = 0xE7FFDEFF;

/// The consoles that a game says it is for.
constexpr std::uint8_t UnitCodeDsiOnly = 3;

bool HasEncryptedCode(const Rom& rom, const melonDS::NDSHeader& header) {
    if (header.IsHomebrew() || header.ARM9ROMOffset < SecureAreaStart ||
        header.ARM9ROMOffset >= SecureAreaEnd ||
        header.ARM9ROMOffset + sizeof(std::uint32_t) > rom.Size()) {
        return false;
    }
    std::uint32_t start;
    std::memcpy(&start, rom.Data() + header.ARM9ROMOffset, sizeof(start));
    return start != SecureAreaDecrypted;
}

bool IsValidHeader(const Rom& rom, const melonDS::NDSHeader& header) {
    const auto fits = [&rom](std::uint32_t offset, std::uint32_t size) {
        return size != 0 && std::uint64_t{offset} + size <= rom.PaddedSize();
    };
    return fits(header.ARM9ROMOffset, header.ARM9Size) &&
           fits(header.ARM7ROMOffset, header.ARM7Size);
}

melonDS::Firmware CreateFirmware(const Config& config) {
    melonDS::Firmware firmware{0};
    auto& user = firmware.GetEffectiveUserData();
    if (!config.user_name.empty()) {
        const std::size_t length = std::min(config.user_name.size(), std::size(user.Nickname));
        std::copy_n(config.user_name.begin(), length, user.Nickname);
        user.NameLength = static_cast<std::uint16_t>(length);
    }
    user.Settings =
        static_cast<std::uint16_t>((user.Settings & ~melonDS::Firmware::Language::Reserved) |
                                   static_cast<std::uint16_t>(config.language));
    user.BirthdayMonth = config.birth_month;
    user.BirthdayDay = config.birth_day;
    firmware.UpdateChecksums();
    return firmware;
}

template <typename Image>
std::unique_ptr<Image> CreateBios(const std::vector<std::uint8_t>& data, const Image& replacement) {
    auto image = std::make_unique<Image>(replacement);
    if (data.size() == image->size()) {
        std::copy(data.begin(), data.end(), image->begin());
    }
    return image;
}

class NdsCore final : public Core, public NdsHost {
public:
    ~NdsCore() override {
        nds.reset();
        SetNdsLog({});
    }

    LoadResult Load(Rom rom, std::vector<std::uint8_t> save, const Config& config) {
        SetNdsLog(config.log);

        melonDS::NDSHeader header;
        if (rom.Size() < sizeof(header)) {
            return LoadResult::ErrorInvalid;
        }
        std::memcpy(&header, rom.Data(), sizeof(header));
        if (!IsValidHeader(rom, header)) {
            return LoadResult::ErrorInvalid;
        }
        if (header.UnitCode == UnitCodeDsiOnly) {
            return LoadResult::ErrorUnsupported;
        }

        melonDS::NDSArgs args;
        args.ARM9BIOS = CreateBios(config.nds_bios9, melonDS::bios_arm9_bin);
        args.ARM7BIOS = CreateBios(config.nds_bios7, melonDS::bios_arm7_bin);
        args.Firmware = CreateFirmware(config);
        args.OutputSampleRate = config.sample_rate;
        if (!config.use_jit) {
            args.JIT.reset();
        }
        nds = std::make_unique<melonDS::NDS>(std::move(args), static_cast<NdsHost*>(this));
        if (HasEncryptedCode(rom, header) && !nds->IsLoadedARM7BIOSKnownNative()) {
            return LoadResult::ErrorEncrypted;
        }
        // The 3D pictures are drawn while the processors run if the host can do both.
        static_cast<melonDS::SoftRenderer&>(nds->GetRenderer3D())
            .SetThreaded(std::thread::hardware_concurrency() > 1, nds->GPU);

        melonDS::NDSCart::NDSCartArgs cart_args;
        if (!save.empty()) {
            cart_args.SRAM = std::make_unique<std::uint8_t[]>(save.size());
            cart_args.SRAMLength = static_cast<std::uint32_t>(save.size());
            std::copy(save.begin(), save.end(), cart_args.SRAM.get());
        }
        const auto rom_size = static_cast<std::uint32_t>(rom.PaddedSize());
        auto cart = melonDS::NDSCart::ParseROM(rom.TakeData(), rom_size,
                                               static_cast<NdsHost*>(this), std::move(cart_args));
        if (!cart) {
            return LoadResult::ErrorInvalid;
        }
        nds->SetNDSCart(std::move(cart));
        nds->Reset();
        // The firmware has no menu to start the game from.
        nds->SetupDirectBoot("game.nds");
        SetClock();
        nds->Start();
        save_changed = false;
        return LoadResult::Success;
    }

    Console GetConsole() const override {
        return Console::NDS;
    }

    Duration RunFrame(const Input& input) override {
        nds->SetKeyMask(~input.buttons & NdsKeys);
        if (input.touching) {
            nds->TouchScreen(std::min<std::uint16_t>(input.touch_x, ScreenWidth - 1),
                             std::min<std::uint16_t>(input.touch_y, ScreenHeight - 1));
        } else {
            nds->ReleaseScreen();
        }
        if (nds->IsLidClosed() != input.lid_closed) {
            nds->SetLidClosed(input.lid_closed);
        }
        blowing = input.blowing;

        frames_since_save++;
        const std::uint32_t lines = nds->RunFrame();

        const int samples = nds->SPU.GetOutputSize();
        audio.resize(static_cast<std::size_t>(samples) * 2);
        if (samples > 0) {
            const int read = nds->SPU.ReadOutput(audio.data(), samples);
            audio.resize(static_cast<std::size_t>(read) * 2);
        }
        return {(lines ? lines : 263) * CyclesPerLine, ClockRate};
    }

    bool IsRunning() const override {
        return nds->IsRunning();
    }

    std::size_t GetScreenCount() const override {
        return 2;
    }

    Screen GetScreen(std::size_t index) const override {
        const auto& gpu = nds->GPU;
        return {gpu.Framebuffer[gpu.FrontBuffer][index].get(), ScreenWidth, ScreenHeight,
                ScreenWidth, false};
    }

    const std::vector<std::int16_t>& GetAudio() const override {
        return audio;
    }

    std::optional<std::vector<std::uint8_t>> TakeSave(bool force) override {
        if (!save_changed || (!force && frames_since_save < FramesUntilSaved)) {
            return std::nullopt;
        }
        save_changed = false;
        const std::uint8_t* const save = nds->GetNDSSave();
        if (!save) {
            return std::nullopt;
        }
        return std::vector<std::uint8_t>(save, save + nds->GetNDSSaveLength());
    }

    std::vector<std::uint8_t> SaveState() override {
        melonDS::Savestate state;
        if (state.Error || !nds->DoSavestate(&state) || state.Error) {
            return {};
        }
        const auto* const data = static_cast<const std::uint8_t*>(state.Buffer());
        return {data, data + state.Length()};
    }

    bool LoadState(const std::uint8_t* data, std::size_t size) override {
        std::vector<std::uint8_t> buffer(data, data + size);
        melonDS::Savestate state{buffer.data(), static_cast<std::uint32_t>(size), false};
        if (state.Error || !nds->DoSavestate(&state) || state.Error) {
            return false;
        }
        SetClock();
        return true;
    }

    void OnSaveWritten() override {
        save_changed = true;
        frames_since_save = 0;
    }

    void ReadMicrophone(std::int16_t* samples, std::size_t count) override {
        if (!blowing) {
            std::fill_n(samples, count, std::int16_t{0});
            return;
        }
        // Blowing into a microphone sounds like noise.
        for (std::size_t i = 0; i < count; i++) {
            noise ^= noise << 13;
            noise ^= noise >> 17;
            noise ^= noise << 5;
            samples[i] = static_cast<std::int16_t>(noise);
        }
    }

private:
    void SetClock() {
        const std::time_t now =
            std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
        std::tm time{};
#ifdef _WIN32
        localtime_s(&time, &now);
#else
        localtime_r(&now, &time);
#endif
        nds->RTC.SetDateTime(time.tm_year + 1900, time.tm_mon + 1, time.tm_mday, time.tm_hour,
                             time.tm_min, std::min(time.tm_sec, 59));
    }

    std::unique_ptr<melonDS::NDS> nds;
    std::vector<std::int16_t> audio;
    bool save_changed = false;
    std::uint32_t frames_since_save = 0;
    bool blowing = false;
    std::uint32_t noise = 0x2545F491;
};

} // namespace

std::unique_ptr<Core> CreateNdsCore(Rom rom, std::vector<std::uint8_t> save, const Config& config,
                                    LoadResult& result) {
    auto core = std::make_unique<NdsCore>();
    result = core->Load(std::move(rom), std::move(save), config);
    if (result != LoadResult::Success) {
        return nullptr;
    }
    return core;
}

} // namespace Handheld
