// Copyright 2026 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <array>

#include "common/logging/log.h"
#include "common/microprofile.h"
#include "common/settings.h"
#include "video_core/renderer_vulkan/vk_instance.h"
#include "video_core/renderer_vulkan/vk_low_latency.h"

MICROPROFILE_DEFINE(Vulkan_LowLatency, "Vulkan", "Low Latency Sleep", MP_RGB(118, 185, 0));

namespace Vulkan {

using Settings::LowLatencyMode;

namespace {

/// Longest wait for the driver in nanoseconds, in case the presentation is stuck
constexpr u64 MAX_SLEEP = 100'000'000;

/// Number of waits in a row without an answer before giving up
constexpr u32 MAX_FAILED_SLEEPS = 5;

vk::AntiLagModeAMD GetAntiLagMode() {
    // When it is off here, the settings of the driver decide
    return Settings::values.low_latency_mode.GetValue() == LowLatencyMode::Off
               ? vk::AntiLagModeAMD::eDriverControl
               : vk::AntiLagModeAMD::eOn;
}

} // Anonymous namespace

LowLatency::LowLatency(const Instance& instance_, bool allowed) : instance{instance_} {
    if (!allowed) {
        return;
    }

    if (instance.IsLowLatency2Supported()) {
        technology = Technology::Reflex;
        const vk::StructureChain semaphore_chain = {
            vk::SemaphoreCreateInfo{},
            vk::SemaphoreTypeCreateInfoKHR{
                .semaphoreType = vk::SemaphoreType::eTimeline,
                .initialValue = 0,
            },
        };
        sleep_semaphore = instance.GetDevice().createSemaphoreUnique(semaphore_chain.get());
        LOG_INFO(Render_Vulkan, "NVIDIA Reflex is available");
    } else if (instance.IsAntiLagSupported()) {
        technology = Technology::AntiLag;
        LOG_INFO(Render_Vulkan, "AMD Anti-Lag is available");
    } else {
        LOG_INFO(Render_Vulkan, "Neither NVIDIA Reflex nor AMD Anti-Lag is available");
    }
}

LowLatency::~LowLatency() = default;

bool LowLatency::NeedsLatencySwapchain() const {
    return technology == Technology::Reflex &&
           Settings::values.low_latency_mode.GetValue() != LowLatencyMode::Off;
}

void LowLatency::SetSwapchain(vk::SwapchainKHR swapchain_) {
    std::scoped_lock lock{swapchain_mutex};
    swapchain = swapchain_;
    swapchain_mode.reset();
}

void LowLatency::BeginFrame() {
    const LowLatencyMode mode = Settings::values.low_latency_mode.GetValue();
    switch (technology) {
    case Technology::Reflex:
        BeginReflexFrame(mode);
        break;
    case Technology::AntiLag:
        BeginAntiLagFrame(mode);
        break;
    default:
        break;
    }
}

void LowLatency::BeginPresent(u64 frame) {
    if (frame == 0) {
        return;
    }

    if (technology == Technology::AntiLag) {
        const vk::AntiLagPresentationInfoAMD presentation_info = {
            .stage = vk::AntiLagStageAMD::ePresent,
            .frameIndex = frame,
        };
        instance.GetDevice().antiLagUpdateAMD({
            .mode = GetAntiLagMode(),
            .maxFPS = 0,
            .pPresentationInfo = &presentation_info,
        });
        return;
    }

    std::scoped_lock lock{swapchain_mutex};
    SetReflexMarker(frame, vk::LatencyMarkerNV::eRendersubmitEnd);
    SetReflexMarker(frame, vk::LatencyMarkerNV::ePresentStart);
}

void LowLatency::EndPresent(u64 frame) {
    if (frame == 0 || technology != Technology::Reflex) {
        return;
    }

    std::scoped_lock lock{swapchain_mutex};
    SetReflexMarker(frame, vk::LatencyMarkerNV::ePresentEnd);
}

void LowLatency::BeginReflexFrame(LowLatencyMode mode) {
    current_frame = 0;
    if (mode == LowLatencyMode::Off || failed_sleeps == MAX_FAILED_SLEEPS) {
        return;
    }

    {
        std::scoped_lock lock{swapchain_mutex};
        if (!swapchain) {
            // It will be created with the next frame
            return;
        }
        if (swapchain_mode != mode) {
            SetReflexMode(mode);
        }
        instance.GetDevice().latencySleepNV(swapchain, {
                                                           .signalSemaphore = *sleep_semaphore,
                                                           .value = ++sleep_value,
                                                       });
    }

    {
        MICROPROFILE_SCOPE(Vulkan_LowLatency);
        const vk::SemaphoreWaitInfoKHR wait_info = {
            .semaphoreCount = 1,
            .pSemaphores = &sleep_semaphore.get(),
            .pValues = &sleep_value,
        };
        if (instance.GetDevice().waitSemaphoresKHR(&wait_info, MAX_SLEEP) == vk::Result::eSuccess) {
            failed_sleeps = 0;
        } else if (++failed_sleeps == MAX_FAILED_SLEEPS) {
            LOG_ERROR(Render_Vulkan, "NVIDIA Reflex does not answer, it will not be used");
            return;
        }
    }

    current_frame = ++last_frame;

    // The commands of the guest are sent to the GPU while the frame is being emulated
    std::scoped_lock lock{swapchain_mutex};
    SetReflexMarker(current_frame, vk::LatencyMarkerNV::eSimulationStart);
    SetReflexMarker(current_frame, vk::LatencyMarkerNV::eInputSample);
    SetReflexMarker(current_frame, vk::LatencyMarkerNV::eSimulationEnd);
    SetReflexMarker(current_frame, vk::LatencyMarkerNV::eRendersubmitStart);
}

void LowLatency::BeginAntiLagFrame(LowLatencyMode mode) {
    const vk::Device device = instance.GetDevice();
    if (mode == LowLatencyMode::Off) {
        if (current_frame != 0) {
            // Stop overriding the settings of the driver
            device.antiLagUpdateAMD({.mode = vk::AntiLagModeAMD::eDriverControl});
            current_frame = 0;
        }
        return;
    }

    MICROPROFILE_SCOPE(Vulkan_LowLatency);
    current_frame = ++last_frame;
    const vk::AntiLagPresentationInfoAMD presentation_info = {
        .stage = vk::AntiLagStageAMD::eInput,
        .frameIndex = current_frame,
    };
    device.antiLagUpdateAMD({
        .mode = vk::AntiLagModeAMD::eOn,
        .maxFPS = 0,
        .pPresentationInfo = &presentation_info,
    });
}

void LowLatency::SetReflexMode(LowLatencyMode mode) {
    // The frame limiter of the emulator already paces the frames
    const vk::LatencySleepModeInfoNV sleep_mode_info = {
        .lowLatencyMode = VK_TRUE,
        .lowLatencyBoost = mode == LowLatencyMode::OnBoost,
        .minimumIntervalUs = 0,
    };
    const vk::Result result =
        instance.GetDevice().setLatencySleepModeNV(swapchain, &sleep_mode_info);
    if (result != vk::Result::eSuccess) {
        LOG_ERROR(Render_Vulkan, "Unable to set the mode of NVIDIA Reflex: {}",
                  vk::to_string(result));
    }
    swapchain_mode = mode;
}

void LowLatency::SetReflexMarker(u64 frame, vk::LatencyMarkerNV marker) {
    if (!swapchain) {
        return;
    }
    instance.GetDevice().setLatencyMarkerNV(swapchain, {
                                                           .presentID = frame,
                                                           .marker = marker,
                                                       });
}

} // namespace Vulkan
