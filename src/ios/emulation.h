// Copyright 2026 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>
#include "common/common_types.h"
#include "common/polyfill_thread.h"
#include "common/settings.h"
#include "core/core.h"
#include "core/frontend/applets/swkbd.h"
#include "core/frontend/emu_window.h"
#include "core/game_save.h"

/// The part of the iOS app that does not depend on UIKit.
namespace IOSFrontend {

struct GameInfo {
    std::string path;
    std::string title;
    std::string publisher;
    u64 program_id{};
    bool is_encrypted{};
    /// Title installed in the emulated console, as opposed to a file the user added.
    bool is_installed{};
    /// 48x48 pixels in RGB565, or empty.
    std::vector<u16> icon;
};

/// Settings that the app exposes. The rest keeps its default value.
struct Options {
    u32 resolution_factor{2};
    bool is_new_3ds{true};
    s32 cpu_clock_percentage{100};
    Settings::LayoutOption landscape_layout{Settings::LayoutOption::LargeScreen};
    bool linear_filtering{true};
    Settings::ScreenUpscaler screen_upscaler{Settings::ScreenUpscaler::None};
    bool async_shader_compilation{true};
    bool use_jit{false};
    /// Runs the vertex shaders of games on the GPU.
    bool use_hw_shaders{true};
    /// Writes each line of the log at once, for automatic checks.
    bool flush_log{false};
    bool enable_sound{true};
    float volume{1.0f};
    /// Language of the emulated console, as a Service::CFG::SystemLanguage.
    int language{1};
};

/// Input state written by the interface and read by the emulated console.
class InputState {
public:
    void SetButton(int button, bool pressed) {
        buttons.at(button).store(pressed, std::memory_order_relaxed);
    }
    bool GetButton(int button) const {
        return buttons.at(button).load(std::memory_order_relaxed);
    }

    /// Coordinates are between -1 and 1. Up and right are positive.
    void SetStick(int stick, float x, float y);
    std::tuple<float, float> GetStick(int stick) const;

    void Reset();

private:
    struct Stick {
        std::atomic<float> x{};
        std::atomic<float> y{};
    };

    std::array<std::atomic<bool>, Settings::NativeButton::NumButtons> buttons{};
    std::array<Stick, Settings::NativeAnalog::NumAnalogs> sticks{};
};

class Window final : public Frontend::EmuWindow {
public:
    Window(const WindowSystemInfo& info, u32 width, u32 height, bool is_portrait);
    ~Window() override;

    void PollEvents() override {}

    void Resize(u32 width, u32 height, bool is_portrait);
};

/// A program asks the user to write something.
struct TextRequest {
    Frontend::KeyboardConfig config;
    /// Why the previous answer was refused.
    Frontend::ValidationError refusal{Frontend::ValidationError::None};
    /// Same, but written by the program itself. Usually empty.
    std::string message;
};

/// Called from the thread that runs the program, except where noted.
struct Callbacks {
    /// The first frame is about to run.
    std::function<void()> on_started;
    /// Shaders are being prepared.
    std::function<void(std::size_t done, std::size_t total)> on_progress;
    /// Emulation stopped by itself. The game cannot go on. Not called after Stop().
    std::function<void(Core::System::ResultStatus status, std::string details)> on_stopped;
    /// A state could not be saved or loaded. The game goes on.
    std::function<void(Core::System::ResultStatus status)> on_state_error;
    /// Answer with AnswerText(), from any thread.
    std::function<void(TextRequest request)> on_text_requested;
    /// Called every second. A speed of 1 is the one of the console.
    std::function<void(double fps, double speed)> on_speed;
};

/// Runs one program at a time on its own thread.
class Emulation {
public:
    static Emulation& GetInstance();

    /// Prepares folders, logs and input. Call once, before anything else.
    /// @param user_directory Where saves and installed titles go. Empty for the usual place.
    void Initialize(const std::string& user_directory = {});

    void Start(const std::string& path, const Frontend::EmuWindow::WindowSystemInfo& window_info,
               u32 width, u32 height, bool is_portrait, const Options& options,
               Callbacks callbacks);

    /// Stops the program and waits for its thread.
    void Stop();

    bool IsRunning() const {
        return thread.joinable();
    }

    /// Pauses or resumes. Pausing returns once the program no longer runs.
    void SetPaused(bool paused);

    void Resize(u32 width, u32 height, bool is_portrait);
    void SetLandscapeLayout(Settings::LayoutOption layout);
    void SwapScreens();
    void SetFrameLimit(double percentage);

    /// Coordinates are in pixels of the drawing area. Returns whether the touch screen is there.
    bool TouchPressed(u32 x, u32 y);
    void TouchMoved(u32 x, u32 y);
    void TouchReleased();

    /// Answers a TextRequest.
    /// @param button Position of the button from the left. The last one confirms the text.
    void AnswerText(std::string text, u8 button);

    void SaveState(u32 slot);
    void LoadState(u32 slot);
    /// Time of each save state of the running program, in seconds since 1970, or 0.
    std::vector<u64> GetSaveStateTimes();

    InputState& GetInput() {
        return *input;
    }

private:
    class Keyboard;

    Emulation();
    ~Emulation();

    void Run(std::stop_token stop_token, std::string path);
    Core::System::ResultStatus RunUntilStopped(const std::stop_token& stop_token,
                                               const std::string& path, std::string& details);
    void ApplyOptions(const Options& options);
    void UpdateLayout();
    void UpdateSpeed();
    /// Returns nothing if the program was stopped.
    std::optional<Frontend::KeyboardData> AskText(TextRequest request);

    std::shared_ptr<InputState> input;
    std::unique_ptr<Window> window;
    Callbacks callbacks;
    std::jthread thread;

    std::mutex window_mutex;
    u32 window_width{};
    u32 window_height{};
    bool window_is_portrait{};
    std::atomic<u64> current_program_id{};
    std::atomic<u64> current_save_state_id{};

    std::mutex pause_mutex;
    std::condition_variable_any pause_cv;
    bool pause_requested{};
    bool is_paused{};
    bool is_loaded{};

    std::mutex text_mutex;
    std::condition_variable_any text_cv;
    std::optional<Frontend::KeyboardData> text_answer;
    std::stop_token run_stop_token;
    std::chrono::steady_clock::time_point last_speed_update;
};

/// Reads the title and the icon of a program. Returns nothing if it is not one.
std::optional<GameInfo> ReadGameInfo(const std::string& path);

/// Programs in a folder and its subfolders, then the ones that are installed.
std::vector<GameInfo> ListGames(const std::string& directory);

/// Returns the saves that the user has to choose from before a game starts, or nothing if there is
/// no doubt. Can take a moment, because it may read the whole file. See Core::GameSave::GetSources.
/// @param games All games, from ListGames.
std::vector<Core::SaveSource> GetSavesToChoose(const GameInfo& game,
                                               const std::vector<GameInfo>& games);

/// Gives a game one of the saves from GetSavesToChoose, or an empty one. Returns false if it could
/// not be created.
bool ChooseSave(const std::string& path, const std::optional<Core::SaveSource>& source);

/// Whether this is a CIA file, which has to be installed before it can run.
bool IsInstallable(const std::string& path);

/// CIA files in a folder and its subfolders.
std::vector<std::string> ListInstallableFiles(const std::string& directory);

enum class InstallResult {
    Success,
    Encrypted,
    Invalid,
    Failed,
};

InstallResult InstallCIA(const std::string& path,
                         std::function<void(std::size_t done, std::size_t total)> on_progress);

} // namespace IOSFrontend
