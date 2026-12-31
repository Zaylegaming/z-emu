// Copyright 2026 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <mutex>
#include <optional>

#include "common/common_types.h"
#include "video_core/renderer_vulkan/vk_common.h"

namespace Settings {
enum class LowLatencyMode : u32;
}

namespace Vulkan {

class Instance;

/**
 * Reduces the time between the inputs and the image with the technology of the GPU, if enabled in
 * the settings: NVIDIA Reflex (VK_NV_low_latency2) or AMD Anti-Lag (VK_AMD_anti_lag).
 *
 * The driver delays the start of the frames so that they do not wait for the GPU once they are
 * emulated. For that it has to know the frames each command and each presentation belong to.
 */
class LowLatency {
public:
    /**
     * @param allowed False for the windows that never use these technologies
     */
    explicit LowLatency(const Instance& instance, bool allowed);
    ~LowLatency();

    /// Returns true when the swapchain has to be created with SwapchainLatencyCreateInfoNV
    [[nodiscard]] bool NeedsLatencySwapchain() const;

    /// Sets the swapchain that has been created for this, or null before destroying it
    void SetSwapchain(vk::SwapchainKHR swapchain);

    /// Waits for the best time to start a frame. The inputs have to be read after this.
    void BeginFrame();

    /// Returns the id of the current frame, or 0 when nothing is enabled
    [[nodiscard]] u64 CurrentFrame() const {
        return current_frame;
    }

    /// Returns the id to use in LatencySubmissionPresentIdNV, or 0 when it is not needed
    [[nodiscard]] u64 CurrentSubmissionFrame() const {
        return technology == Technology::Reflex ? current_frame : 0;
    }

    /// Have to be called right before and right after a frame is presented
    void BeginPresent(u64 frame);
    void EndPresent(u64 frame);

private:
    enum class Technology {
        None,
        Reflex,
        AntiLag,
    };

    void BeginReflexFrame(Settings::LowLatencyMode mode);
    void BeginAntiLagFrame(Settings::LowLatencyMode mode);

    void SetReflexMode(Settings::LowLatencyMode mode);
    void SetReflexMarker(u64 frame, vk::LatencyMarkerNV marker);

private:
    const Instance& instance;
    Technology technology{Technology::None};
    u64 current_frame{};
    u64 last_frame{};

    // NVIDIA Reflex
    std::mutex swapchain_mutex;
    vk::SwapchainKHR swapchain;
    std::optional<Settings::LowLatencyMode> swapchain_mode;
    vk::UniqueSemaphore sleep_semaphore;
    u64 sleep_value{};
    u32 failed_sleeps{};
};

} // namespace Vulkan
