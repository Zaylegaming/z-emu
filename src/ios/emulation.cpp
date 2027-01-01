// Copyright 2026 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include "ios/emulation.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>
#ifdef __APPLE__
#include <pthread.h>
#endif
#include "audio_core/dsp_interface.h"
#include "audio_core/sink_details.h"
#include "common/file_util.h"
#include "common/logging/backend.h"
#include "common/logging/filter.h"
#include "common/logging/log.h"
#include "common/param_package.h"
#include "common/scope_exit.h"
#include "common/string_util.h"
#include "common/thread.h"
#include "core/core.h"
#include "core/frontend/applets/default_applets.h"
#include "core/frontend/input.h"
#include "core/hle/service/am/am.h"
#include "core/hle/service/cfg/cfg.h"
#include "core/hle/service/service.h"
#include "core/loader/loader.h"
#include "core/loader/smdh.h"
#include "core/savestate.h"
#include "input_common/main.h"
#include "network/network.h"
#include "video_core/gpu.h"
#include "video_core/rasterizer_interface.h"
#include "video_core/renderer_base.h"

namespace IOSFrontend {

namespace {

constexpr char INPUT_ENGINE[] = "ios";

class Button final : public Input::ButtonDevice {
public:
    explicit Button(std::shared_ptr<InputState> state_, int id_)
        : state{std::move(state_)}, id{id_} {}

    bool GetStatus() const override {
        return state->GetButton(id);
    }

private:
    std::shared_ptr<InputState> state;
    int id;
};

class ButtonFactory final : public Input::Factory<Input::ButtonDevice> {
public:
    explicit ButtonFactory(std::shared_ptr<InputState> state_) : state{std::move(state_)} {}

    std::unique_ptr<Input::ButtonDevice> Create(const Common::ParamPackage& params) override {
        return std::make_unique<Button>(state, params.Get("id", 0));
    }

private:
    std::shared_ptr<InputState> state;
};

class Stick final : public Input::AnalogDevice {
public:
    explicit Stick(std::shared_ptr<InputState> state_, int id_)
        : state{std::move(state_)}, id{id_} {}

    std::tuple<float, float> GetStatus() const override {
        return state->GetStick(id);
    }

private:
    std::shared_ptr<InputState> state;
    int id;
};

class StickFactory final : public Input::Factory<Input::AnalogDevice> {
public:
    explicit StickFactory(std::shared_ptr<InputState> state_) : state{std::move(state_)} {}

    std::unique_ptr<Input::AnalogDevice> Create(const Common::ParamPackage& params) override {
        return std::make_unique<Stick>(state, params.Get("id", 0));
    }

private:
    std::shared_ptr<InputState> state;
};

std::string MakeInputParams(int id) {
    Common::ParamPackage params;
    params.Set("engine", INPUT_ENGINE);
    params.Set("id", id);
    return params.Serialize();
}

template <std::size_t N>
std::string ReadSMDHString(const std::array<char16_t, N>& text) {
    const auto end = std::find(text.begin(), text.end(), u'\0');
    std::string result = Common::UTF16ToUTF8(std::u16string{text.begin(), end});
    std::replace(result.begin(), result.end(), '\n', ' ');
    return Common::StripSpaces(result);
}

std::string GetFileName(const std::string& path) {
    std::string name;
    std::string extension;
    Common::SplitPath(path, nullptr, &name, &extension);
    return name;
}

/// Calls a function with the path of each file in a folder and its subfolders.
template <typename Function>
void ForEachFile(const std::string& directory, Function&& function) {
    FileUtil::ForeachDirectoryEntry(
        nullptr, directory, [&](u64*, const std::string& parent, const std::string& name) {
            // Skip hidden files, such as the ones that macOS adds to archives.
            if (name.empty() || name[0] == '.') {
                return true;
            }
            const std::string path = parent.ends_with('/') ? parent + name : parent + '/' + name;
            if (FileUtil::IsDirectory(path)) {
                ForEachFile(path, function);
            } else {
                function(path);
            }
            return true;
        });
}

void FindPrograms(const std::string& directory, bool is_installed, std::vector<GameInfo>& games) {
    ForEachFile(directory, [&](const std::string& path) {
        if (auto game = ReadGameInfo(path); game) {
            game->is_installed = is_installed;
            games.push_back(std::move(*game));
        }
    });
}

} // Anonymous namespace

/// Shows the keyboard of the device when a program needs one. The program waits for the answer.
class Emulation::Keyboard final : public Frontend::SoftwareKeyboard {
public:
    explicit Keyboard(Emulation& emulation_) : emulation{emulation_} {}

    void Execute(const Frontend::KeyboardConfig& config_) override {
        SoftwareKeyboard::Execute(config_);
        TextRequest request{.config = config, .message = std::exchange(error_message, {})};
        do {
            const auto answer = emulation.AskText(request);
            if (!answer) {
                return;
            }
            request.message.clear();
            request.refusal = Finalize(answer->text, answer->button);
        } while (request.refusal != Frontend::ValidationError::None);
    }

    void ShowError(const std::string& error) override {
        // The program usually asks again, so show it at that time.
        error_message = error;
    }

private:
    Emulation& emulation;
    std::string error_message;
};

void InputState::SetStick(int stick, float x, float y) {
    const float length = std::hypot(x, y);
    if (length > 1.0f) {
        x /= length;
        y /= length;
    }
    sticks.at(stick).x.store(x, std::memory_order_relaxed);
    sticks.at(stick).y.store(y, std::memory_order_relaxed);
}

std::tuple<float, float> InputState::GetStick(int stick) const {
    return {sticks.at(stick).x.load(std::memory_order_relaxed),
            sticks.at(stick).y.load(std::memory_order_relaxed)};
}

void InputState::Reset() {
    for (auto& button : buttons) {
        button.store(false, std::memory_order_relaxed);
    }
    for (auto& stick : sticks) {
        stick.x.store(0.0f, std::memory_order_relaxed);
        stick.y.store(0.0f, std::memory_order_relaxed);
    }
}

Window::Window(const WindowSystemInfo& info, u32 width, u32 height, bool is_portrait) {
    window_info = info;
    Resize(width, height, is_portrait);
}

Window::~Window() = default;

void Window::Resize(u32 width, u32 height, bool is_portrait) {
    UpdateCurrentFramebufferLayout(width, height, is_portrait);
}

Emulation& Emulation::GetInstance() {
    static Emulation instance;
    return instance;
}

Emulation::Emulation() : input{std::make_shared<InputState>()} {}

Emulation::~Emulation() {
    Stop();
}

void Emulation::Initialize(const std::string& user_directory) {
    if (!user_directory.empty()) {
        FileUtil::SetUserPath(user_directory.ends_with('/') ? user_directory
                                                            : user_directory + '/');
    }
    Common::Log::Initialize();
    Common::Log::Start();
    Common::Log::Filter filter;
    filter.ParseFilterString("*:Info");
    Common::Log::SetGlobalFilter(filter);

    Network::Init();
    Input::RegisterFactory<Input::ButtonDevice>(INPUT_ENGINE,
                                                std::make_shared<ButtonFactory>(input));
    Input::RegisterFactory<Input::AnalogDevice>(INPUT_ENGINE,
                                                std::make_shared<StickFactory>(input));
    InputCommon::Init();

    auto& profile = Settings::values.current_input_profile;
    for (int i = 0; i < Settings::NativeButton::NumButtons; ++i) {
        profile.buttons[i] = MakeInputParams(i);
    }
    for (int i = 0; i < Settings::NativeAnalog::NumAnalogs; ++i) {
        profile.analogs[i] = MakeInputParams(i);
    }
    profile.motion_device = "engine:null";
    profile.touch_device = "engine:emu_window";

    for (const auto& service_module : Service::service_module_map) {
        Settings::values.lle_modules.emplace(service_module.name, false);
    }

    ApplyOptions({});
}

void Emulation::ApplyOptions(const Options& options) {
    auto& values = Settings::values;
    values.graphics_api = Settings::GraphicsAPI::Vulkan;
    values.use_cpu_jit = options.use_jit;
    values.use_shader_jit = options.use_jit;
    values.use_fastinterp = true;
    values.use_hw_shader = options.use_hw_shaders;
    values.instant_debug_log = options.flush_log;
    values.cpu_clock_percentage = options.cpu_clock_percentage;
    values.is_new_3ds = options.is_new_3ds;
    values.resolution_factor = options.resolution_factor;
    values.filter_mode = options.linear_filtering;
    values.screen_upscaler = options.screen_upscaler;
    values.async_shader_compilation = options.async_shader_compilation;
    values.layout_option = options.landscape_layout;
    values.portrait_layout_option = Settings::PortraitLayoutOption::PortraitTopFullWidth;
    values.swap_screen = false;
    values.frame_limit = 100;
    values.output_type =
        options.enable_sound ? AudioCore::SinkType::Auto : AudioCore::SinkType::Null;
    values.volume = options.volume;
}

void Emulation::Start(const std::string& path,
                      const Frontend::EmuWindow::WindowSystemInfo& window_info, u32 width,
                      u32 height, bool is_portrait, const Options& options, Callbacks callbacks_) {
    Stop();
    callbacks = std::move(callbacks_);
    input->Reset();
    pause_requested = false;
    is_paused = false;
    is_loaded = false;
    window_width = width;
    window_height = height;
    window_is_portrait = is_portrait;
    ApplyOptions(options);
    if (auto cfg = Service::CFG::GetModule(Core::System::GetInstance()); cfg) {
        cfg->SetSystemLanguage(static_cast<Service::CFG::SystemLanguage>(options.language));
        cfg->UpdateConfigNANDSavegame();
    }
    window = std::make_unique<Window>(window_info, width, height, is_portrait);
    thread = std::jthread([this, path](std::stop_token stop_token) { Run(stop_token, path); });
}

void Emulation::Stop() {
    if (!thread.joinable()) {
        return;
    }
    thread.request_stop();
    pause_cv.notify_all();
    text_cv.notify_all();
    thread.join();
    std::scoped_lock lock{window_mutex};
    window.reset();
}

void Emulation::Run(std::stop_token stop_token, std::string path) {
    Common::SetCurrentThreadName("Emulation");
#ifdef __APPLE__
    // Ask for the fast cores. The user waits for this thread at each frame.
    pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
#endif
    run_stop_token = stop_token;
    std::string details;
    const auto result = RunUntilStopped(stop_token, path, details);

    auto& system = Core::System::GetInstance();
    system.Shutdown();
    {
        std::scoped_lock lock{pause_mutex};
        is_loaded = false;
        is_paused = false;
    }
    pause_cv.notify_all();

    if (!stop_token.stop_requested() && callbacks.on_stopped) {
        callbacks.on_stopped(result, std::move(details));
    }
}

Core::System::ResultStatus Emulation::RunUntilStopped(const std::stop_token& stop_token,
                                                      const std::string& path,
                                                      std::string& details) {
    using ResultStatus = Core::System::ResultStatus;
    auto& system = Core::System::GetInstance();

    u64 program_id{};
    FileUtil::SetCurrentRomPath(path);
    std::unique_ptr<Loader::AppLoader> loader = Loader::GetLoader(path);
    if (loader) {
        loader->ReadProgramId(program_id);
        system.RegisterAppLoaderEarly(loader);
    }
    current_program_id = program_id;
    system.ApplySettings();
    Settings::LogSettings();
    Frontend::RegisterDefaultApplets(system);
    if (callbacks.on_text_requested) {
        system.RegisterSoftwareKeyboard(std::make_shared<Keyboard>(*this));
    }

    if (const auto result = system.Load(*window, path); result != ResultStatus::Success) {
        details = system.GetStatusDetails();
        return result;
    }
    current_save_state_id = system.GetAppLoader().GetSaveStateId();

    system.GPU().ApplyPerProgramSettings(program_id);
    std::atomic<bool> stop_loading{false};
    const std::stop_callback on_stop{stop_token, [&stop_loading] { stop_loading = true; }};
    system.GPU().Renderer().Rasterizer()->LoadDefaultDiskResources(
        stop_loading, [this](VideoCore::LoadCallbackStage, std::size_t done, std::size_t total,
                             const std::string&) {
            if (callbacks.on_progress) {
                callbacks.on_progress(done, total);
            }
        });

    system.RegisterCoreLoopThreadId();
    {
        std::scoped_lock lock{pause_mutex};
        is_loaded = true;
    }
    // The size may have changed while the program was loading.
    UpdateLayout();
    if (callbacks.on_started) {
        callbacks.on_started();
    }

    while (!stop_token.stop_requested()) {
        {
            std::unique_lock lock{pause_mutex};
            if (pause_requested) {
                lock.unlock();
                system.DSP().SetOutputPaused(true);
                system.GPU().Renderer().WaitIdle();
                lock.lock();
                is_paused = true;
                pause_cv.notify_all();
                Common::CondvarWait(pause_cv, lock, stop_token,
                                    [this] { return !pause_requested; });
                is_paused = false;
                system.DSP().SetOutputPaused(false);
                continue;
            }
        }
        const auto result = system.RunLoop();
        if (result == ResultStatus::Success) {
            UpdateSpeed();
            continue;
        }
        details = system.GetStatusDetails();
        if (result == ResultStatus::ErrorSavestate ||
            result == ResultStatus::ErrorSavestateBuildMismatch) {
            // The program itself is fine.
            LOG_ERROR(Frontend, "Save state error: {}", details);
            if (callbacks.on_state_error) {
                callbacks.on_state_error(result);
            }
            continue;
        }
        return result;
    }
    return ResultStatus::Success;
}

void Emulation::UpdateSpeed() {
    if (!callbacks.on_speed) {
        return;
    }
    const auto now = std::chrono::steady_clock::now();
    if (now - last_speed_update < std::chrono::seconds{1}) {
        return;
    }
    last_speed_update = now;
    const auto stats = Core::System::GetInstance().GetAndResetPerfStats();
    callbacks.on_speed(stats.game_fps, stats.emulation_speed);
}

std::optional<Frontend::KeyboardData> Emulation::AskText(TextRequest request) {
    {
        std::scoped_lock lock{text_mutex};
        text_answer.reset();
    }
    // Nothing runs while waiting, so this counts as a pause.
    Core::System::GetInstance().GPU().Renderer().WaitIdle();
    {
        std::scoped_lock lock{pause_mutex};
        is_paused = true;
    }
    pause_cv.notify_all();
    SCOPE_EXIT({
        std::scoped_lock lock{pause_mutex};
        is_paused = false;
    });

    callbacks.on_text_requested(std::move(request));
    std::unique_lock lock{text_mutex};
    Common::CondvarWait(text_cv, lock, run_stop_token, [this] { return text_answer.has_value(); });
    return std::exchange(text_answer, std::nullopt);
}

void Emulation::AnswerText(std::string text, u8 button) {
    {
        std::scoped_lock lock{text_mutex};
        text_answer = Frontend::KeyboardData{std::move(text), button};
    }
    text_cv.notify_all();
}

void Emulation::SetPaused(bool paused) {
    std::unique_lock lock{pause_mutex};
    pause_requested = paused;
    pause_cv.notify_all();
    if (paused && is_loaded) {
        // Do not wait forever: the caller is the interface.
        pause_cv.wait_for(lock, std::chrono::seconds{2},
                          [this] { return is_paused || !is_loaded || !pause_requested; });
    }
}

void Emulation::UpdateLayout() {
    std::scoped_lock lock{window_mutex};
    if (!window) {
        return;
    }
    window->Resize(window_width, window_height, window_is_portrait);
}

void Emulation::Resize(u32 width, u32 height, bool is_portrait) {
    {
        std::scoped_lock lock{window_mutex};
        window_width = width;
        window_height = height;
        window_is_portrait = is_portrait;
    }
    UpdateLayout();
}

void Emulation::SetLandscapeLayout(Settings::LayoutOption layout) {
    Settings::values.layout_option = layout;
    UpdateLayout();
}

void Emulation::SwapScreens() {
    Settings::values.swap_screen = !Settings::values.swap_screen.GetValue();
    UpdateLayout();
}

void Emulation::SetFrameLimit(double percentage) {
    Settings::values.frame_limit = percentage;
}

bool Emulation::TouchPressed(u32 x, u32 y) {
    std::scoped_lock lock{window_mutex};
    return window && window->TouchPressed(x, y);
}

void Emulation::TouchMoved(u32 x, u32 y) {
    std::scoped_lock lock{window_mutex};
    if (window) {
        window->TouchMoved(x, y);
    }
}

void Emulation::TouchReleased() {
    std::scoped_lock lock{window_mutex};
    if (window) {
        window->TouchReleased();
    }
}

void Emulation::SaveState(u32 slot) {
    Core::System::GetInstance().SendSignal(Core::System::Signal::Save, slot);
}

void Emulation::LoadState(u32 slot) {
    Core::System::GetInstance().SendSignal(Core::System::Signal::Load, slot);
}

std::vector<u64> Emulation::GetSaveStateTimes() {
    std::vector<u64> times(Core::SaveStateSlotCount);
    for (const auto& state : Core::ListSaveStates(current_program_id, current_save_state_id, 0)) {
        if (state.slot < times.size()) {
            times[state.slot] = state.time;
        }
    }
    return times;
}

std::optional<GameInfo> ReadGameInfo(const std::string& path) {
    const auto loader = Loader::GetLoader(path);
    if (!loader) {
        return std::nullopt;
    }
    bool is_executable{};
    if (loader->IsExecutable(is_executable) == Loader::ResultStatus::Success && !is_executable) {
        return std::nullopt;
    }

    GameInfo game;
    game.path = path;
    loader->ReadProgramId(game.program_id);

    std::vector<u8> data;
    const auto result = loader->ReadIcon(data, true);
    game.is_encrypted = result == Loader::ResultStatus::ErrorEncrypted;

    Loader::SMDH smdh{};
    if (result == Loader::ResultStatus::Success && data.size() >= sizeof(Loader::SMDH)) {
        std::memcpy(&smdh, data.data(), sizeof(Loader::SMDH));
        if (smdh.IsValid()) {
            const auto& title =
                smdh.titles[static_cast<std::size_t>(Loader::SMDH::TitleLanguage::English)];
            // Homebrew programs have their name in the short title and a description in the other.
            game.title = game.program_id == 0 ? ReadSMDHString(title.short_title)
                                              : ReadSMDHString(title.long_title);
            game.publisher = ReadSMDHString(title.publisher);
            game.icon = smdh.GetIcon(true);
        }
    }
    if (game.title.empty()) {
        game.title = GetFileName(path);
    }
    return game;
}

std::vector<GameInfo> ListGames(const std::string& directory) {
    std::vector<GameInfo> games;
    FindPrograms(directory, false, games);
    FindPrograms(FileUtil::GetUserPath(FileUtil::UserPath::SDMCDir) +
                     "Nintendo 3DS/00000000000000000000000000000000/"
                     "00000000000000000000000000000000/title/00040000",
                 true, games);
    FindPrograms(FileUtil::GetUserPath(FileUtil::UserPath::NANDDir) +
                     "00000000000000000000000000000000/title/00040010",
                 true, games);
    std::stable_sort(games.begin(), games.end(), [](const GameInfo& a, const GameInfo& b) {
        return Common::ToLower(a.title) < Common::ToLower(b.title);
    });
    return games;
}

std::vector<Core::SaveSource> GetSavesToChoose(const GameInfo& game,
                                               const std::vector<GameInfo>& games) {
    const auto loader = Loader::GetLoader(game.path);
    const auto save = loader ? loader->GetSave() : nullptr;
    if (!save) {
        return {};
    }
    auto sources = save->GetSources();
    if (sources.size() == 1 && sources[0].type == Core::SaveSource::Type::Shared &&
        std::none_of(games.begin(), games.end(), [&game](const GameInfo& other) {
            return other.path != game.path && (other.program_id == game.program_id ||
                                               Common::ToLower(GetFileName(other.path)) ==
                                                   Common::ToLower(GetFileName(game.path)));
        })) {
        // The save is from before games were told apart, and can only be the one of this game.
        return {};
    }
    return sources;
}

bool ChooseSave(const std::string& path, const std::optional<Core::SaveSource>& source) {
    const auto loader = Loader::GetLoader(path);
    const auto save = loader ? loader->GetSave() : nullptr;
    return save && (source ? save->StartWith(*source) : save->StartEmpty());
}

bool IsInstallable(const std::string& path) {
    const std::string name = Common::ToLower(path);
    return name.ends_with(".cia") || name.ends_with(".zcia");
}

std::vector<std::string> ListInstallableFiles(const std::string& directory) {
    std::vector<std::string> files;
    ForEachFile(directory, [&files](const std::string& path) {
        if (IsInstallable(path)) {
            files.push_back(path);
        }
    });
    std::sort(files.begin(), files.end());
    return files;
}

InstallResult InstallCIA(const std::string& path,
                         std::function<void(std::size_t, std::size_t)> on_progress) {
    switch (Service::AM::InstallCIA(path, std::move(on_progress))) {
    case Service::AM::InstallStatus::Success:
        return InstallResult::Success;
    case Service::AM::InstallStatus::ErrorEncrypted:
        return InstallResult::Encrypted;
    case Service::AM::InstallStatus::ErrorInvalid:
        return InstallResult::Invalid;
    default:
        return InstallResult::Failed;
    }
}

} // namespace IOSFrontend
