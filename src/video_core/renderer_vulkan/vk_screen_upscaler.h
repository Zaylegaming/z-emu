// Copyright 2026 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <array>
#include <memory>
#include <vector>

#include "common/common_types.h"
#include "common/math_util.h"
#include "video_core/renderer_vulkan/vk_resource_pool.h"
#include "video_core/screen_upscaling.h"

VK_DEFINE_HANDLE(VmaAllocation)

namespace Vulkan {

class DescriptorUpdateQueue;
class Instance;
class RenderManager;
class Scheduler;

/// Scales the images of the 3DS screens with AMD FSR 1.0 or NVIDIA Image Scaling
class ScreenUpscaler {
public:
    explicit ScreenUpscaler(const Instance& instance, Scheduler& scheduler,
                            RenderManager& renderpass_cache, DescriptorUpdateQueue& update_queue);
    ~ScreenUpscaler();

    /// Starts a new set of screens. The images returned before this can be overwritten.
    void Reset();

    /**
     * Draws a part of a texture in an image of the given size, as chosen in the settings.
     * Has to be called outside of render passes.
     * @returns The image in the general layout, or null when the screen has to be drawn as is
     */
    vk::ImageView Upscale(vk::ImageView source, const Common::Rectangle<u32>& src_rect, u32 width,
                          u32 height);

private:
    struct Image;

    /// Returns an image that nothing uses since the last reset, creating it if needed
    Image& AcquireImage(u32 width, u32 height);

    void Draw(const VideoCore::UpscalerPass& pass, vk::ImageView source, const Image& target);

    vk::Pipeline GetPipeline(VideoCore::UpscalerShader shader);

private:
    const Instance& instance;
    Scheduler& scheduler;
    RenderManager& renderpass_cache;
    DescriptorUpdateQueue& update_queue;

    DescriptorHeap descriptor_heap;
    vk::UniquePipelineLayout pipeline_layout;
    vk::UniqueRenderPass renderpass;
    vk::UniqueSampler sampler;
    vk::UniqueShaderModule vertex_shader;
    std::array<vk::UniquePipeline, static_cast<std::size_t>(VideoCore::UpscalerShader::Count)>
        pipelines;

    vk::Buffer coefficient_buffer;
    VmaAllocation coefficient_allocation{};

    std::vector<std::unique_ptr<Image>> images;
};

} // namespace Vulkan
