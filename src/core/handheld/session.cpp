// Copyright 2026 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <cstring>
#include "audio_core/audio_types.h"
#include "audio_core/dsp_interface.h"
#include "common/common_paths.h"
#include "common/file_util.h"
#include "common/logging/log.h"
#include "common/settings.h"
#include "core/3ds.h"
#include "core/core.h"
#include "core/core_timing.h"
#include "core/frontend/framebuffer_layout.h"
#include "core/handheld/session.h"
#include "core/hle/service/cfg/cfg.h"
#include "core/hle/service/hid/hid.h"
#include "core/memory.h"
#include "video_core/gpu.h"

namespace Core {

namespace {

/// Where the pictures are for the renderer. Each one gets half of the video memory.
constexpr PAddr TopFramebuffer = Memory::VRAM_PADDR;
constexpr PAddr BottomFramebuffer = Memory::VRAM_PADDR + Memory::VRAM_SIZE / 2;

/// The width of the picture that has the shape of the top screen of the 3DS, with a screen of the
/// DS in its middle. This screen has the shape of the bottom one.
constexpr u32 NdsTopWidth = 320;

constexpr u32 Black = 0x000000FF;

void Log(Handheld::LogLevel level, const std::string& message) {
    switch (level) {
    case Handheld::LogLevel::Debug:
        LOG_TRACE(Core, "{}", message);
        break;
    case Handheld::LogLevel::Info:
        LOG_DEBUG(Core, "{}", message);
        break;
    case Handheld::LogLevel::Warning:
        LOG_WARNING(Core, "{}", message);
        break;
    case Handheld::LogLevel::Error:
        LOG_ERROR(Core, "{}", message);
        break;
    }
}

std::vector<u8> ReadFile(const std::string& path) {
    FileUtil::IOFile file{path, "rb"};
    if (!file.IsOpen()) {
        return {};
    }
    std::vector<u8> data(file.GetSize());
    if (file.ReadBytes(data.data(), data.size()) != data.size()) {
        LOG_ERROR(Core, "Could not read {}", path);
        return {};
    }
    return data;
}

std::vector<u8> ReadSystemFile(const std::string& name) {
    const std::string path = FileUtil::GetUserPath(FileUtil::UserPath::SysDataDir) + name;
    return FileUtil::Exists(path) ? ReadFile(path) : std::vector<u8>{};
}

Handheld::Language GetLanguage(System& system) {
    const auto cfg = Service::CFG::GetModule(system);
    // The first languages of the 3DS are the ones of the DS.
    const auto language = cfg ? cfg->GetSystemLanguage() : Service::CFG::LANGUAGE_EN;
    return language <= Service::CFG::LANGUAGE_ES ? static_cast<Handheld::Language>(language)
                                                 : Handheld::Language::English;
}

Handheld::Config CreateConfig(System& system, Handheld::Console console) {
    Handheld::Config config;
    config.sample_rate = AudioCore::native_sample_rate;
    config.use_jit = Settings::values.use_cpu_jit.GetValue();
    config.log = Log;
    if (console == Handheld::Console::GBA) {
        config.gba_bios = ReadSystemFile("gba_bios.bin");
        return config;
    }

    config.nds_bios9 = ReadSystemFile("bios9.bin");
    config.nds_bios7 = ReadSystemFile("bios7.bin");
    config.language = GetLanguage(system);
    if (const auto cfg = Service::CFG::GetModule(system)) {
        config.user_name = cfg->GetUsername();
        std::tie(config.birth_month, config.birth_day) = cfg->GetBirthday();
    }
    return config;
}

/// Copies a screen into a framebuffer of the 3DS, which starts with the left column of the screen,
/// from its bottom to its top.
/// @param scale How many times each pixel is repeated in both directions.
/// @param margin The width of the black borders on the left and on the right.
VideoCore::GPU::ExternalFramebuffer CopyScreen(System& system, PAddr address,
                                               const Handheld::Screen& screen, u32 scale,
                                               u32 margin, std::vector<u32>& column) {
    const u32 height = screen.height * scale;
    u8* out = system.Memory().GetPhysicalPointer(address);
    column.assign(height, Black);
    const std::size_t column_size = height * sizeof(u32);
    const auto write_columns = [&](u32 count) {
        for (u32 i = 0; i < count; i++) {
            std::memcpy(out, column.data(), column_size);
            out += column_size;
        }
    };

    write_columns(margin * scale);
    for (u32 x = 0; x < screen.width; x++) {
        const u32* pixel = screen.pixels + (screen.height - 1) * screen.stride + x;
        for (u32 row = 0; row < height; row += scale) {
            const u32 color = *pixel;
            pixel -= screen.stride;
            const u32 red = (screen.red_is_low ? color : color >> 16) & 0xFF;
            const u32 green = (color >> 8) & 0xFF;
            const u32 blue = (screen.red_is_low ? color >> 16 : color) & 0xFF;
            std::fill_n(column.begin() + row, scale, red << 24 | green << 16 | blue << 8 | 0xFF);
        }
        write_columns(scale);
    }
    std::fill(column.begin(), column.end(), Black);
    write_columns(margin * scale);

    return {address, (screen.width + 2 * margin) * scale, height};
}

} // namespace

std::unique_ptr<HandheldSession> HandheldSession::Create(System& system, Handheld::Console console,
                                                         Handheld::Rom rom,
                                                         const std::string& rom_path,
                                                         const std::string& name,
                                                         Handheld::LoadResult& result) {
    // Games of both consoles can have the same name.
    const std::string save_path = FileUtil::GetUserPath(FileUtil::UserPath::HandheldSavesDir) +
                                  (console == Handheld::Console::GBA ? "gba/" : "nds/") + name +
                                  ".sav";
    std::vector<u8> save;
    if (FileUtil::Exists(save_path)) {
        save = ReadFile(save_path);
    } else {
        // Other emulators keep the save next to the game. Continue from there.
        const std::string other_path = rom_path.substr(0, rom_path.rfind('.')) + ".sav";
        if (FileUtil::Exists(other_path)) {
            LOG_INFO(Core, "Copying the save that is next to the game");
            save = ReadFile(other_path);
        }
    }

    auto core = Handheld::CreateCore(console, std::move(rom), std::move(save),
                                     CreateConfig(system, console), result);
    if (!core) {
        return nullptr;
    }
    return std::unique_ptr<HandheldSession>(
        new HandheldSession(system, std::move(core), save_path));
}

HandheldSession::HandheldSession(System& system_, std::unique_ptr<Handheld::Core> core_,
                                 std::string save_path_)
    : system{system_}, core{std::move(core_)}, save_path{std::move(save_path_)} {}

HandheldSession::~HandheldSession() {
    WriteSave(true);
}

bool HandheldSession::RunFrame() {
    const Handheld::Duration duration = core->RunFrame(ReadInput());
    PresentAudio();
    AdvanceTime(duration);
    PresentFrame();
    WriteSave(false);
    return core->IsRunning();
}

std::vector<u8> HandheldSession::SaveState() const {
    return core->SaveState();
}

bool HandheldSession::LoadState(std::span<const u8> state) {
    return core->LoadState(state.data(), state.size());
}

Handheld::Input HandheldSession::ReadInput() {
    if (is_input_reload_pending.exchange(false)) {
        const auto& buttons = Settings::values.current_input_profile.buttons;
        blow_button = Input::CreateDevice<Input::ButtonDevice>(buttons[Settings::NativeButton::ZL]);
        lid_button = Input::CreateDevice<Input::ButtonDevice>(buttons[Settings::NativeButton::ZR]);
    }

    Handheld::Input input;
    const auto hid = Service::HID::GetModule(system);
    if (!hid) {
        return input;
    }

    const Service::HID::PadState& pad = hid->GetState();
    const auto add = [&input](Handheld::Button button, bool pressed) {
        if (pressed) {
            input.buttons |= button;
        }
    };
    add(Handheld::ButtonA, pad.a);
    add(Handheld::ButtonB, pad.b);
    add(Handheld::ButtonX, pad.x);
    add(Handheld::ButtonY, pad.y);
    add(Handheld::ButtonL, pad.l);
    add(Handheld::ButtonR, pad.r);
    add(Handheld::ButtonStart, pad.start);
    add(Handheld::ButtonSelect, pad.select);
    add(Handheld::ButtonUp, pad.up || pad.circle_up);
    add(Handheld::ButtonDown, pad.down || pad.circle_down);
    add(Handheld::ButtonLeft, pad.left || pad.circle_left);
    add(Handheld::ButtonRight, pad.right || pad.circle_right);

    if (core->GetScreenCount() > 1) {
        const Handheld::Screen screen = core->GetScreen(1);
        const Service::HID::TouchDataEntry touch = hid->GetTouchState();
        input.touching = touch.valid != 0;
        input.touch_x = static_cast<u16>(touch.x * screen.width / kScreenBottomWidth);
        input.touch_y = static_cast<u16>(touch.y * screen.height / kScreenBottomHeight);
        input.blowing = blow_button->GetStatus();
        input.lid_closed = lid_button->GetStatus();
    }
    return input;
}

void HandheldSession::PresentFrame() {
    // Windows are larger than the screens of these consoles. Repeating the pixels first keeps their
    // edges sharp when the renderer smooths the picture.
    const bool is_nds = core->GetConsole() == Handheld::Console::NDS;
    const u32 scale = is_nds ? 2 : 3;
    const Handheld::Screen top = core->GetScreen(0);
    const auto top_framebuffer = CopyScreen(system, TopFramebuffer, top, scale,
                                            is_nds ? (NdsTopWidth - top.width) / 2 : 0, column);
    const auto bottom_framebuffer =
        is_nds ? CopyScreen(system, BottomFramebuffer, core->GetScreen(1), scale, 0, column)
               : top_framebuffer;
    system.GPU().PresentExternalFrame(top_framebuffer, bottom_framebuffer);
}

void HandheldSession::PresentAudio() {
    using Sample = std::array<s16, 2>;
    const std::vector<s16>& audio = core->GetAudio();
    system.DSP().OutputExternalSamples(
        {reinterpret_cast<const Sample*>(audio.data()), audio.size() / 2});
}

void HandheldSession::AdvanceTime(const Handheld::Duration& duration) {
    const u64 scaled = duration.cycles * BASE_CLOCK_RATE_ARM11 + tick_remainder;
    tick_remainder = scaled % duration.cycles_per_second;
    system.CoreTiming().Skip(static_cast<s64>(scaled / duration.cycles_per_second));
}

void HandheldSession::WriteSave(bool force) {
    const auto save = core->TakeSave(force);
    if (!save) {
        return;
    }
    if (!FileUtil::CreateFullPath(save_path)) {
        LOG_ERROR(Core, "Could not create the folder for {}", save_path);
        return;
    }
    FileUtil::IOFile file{save_path, "wb"};
    if (!file.IsOpen() || file.WriteBytes(save->data(), save->size()) != save->size()) {
        LOG_ERROR(Core, "Could not write {}", save_path);
    }
}

} // namespace Core
