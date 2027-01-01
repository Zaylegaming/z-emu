// Copyright 2026 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <cstring>

#include "common/assert.h"
#include "common/logging/log.h"
#include "common/settings.h"
#include "video_core/renderer_vulkan/vk_descriptor_update_queue.h"
#include "video_core/renderer_vulkan/vk_instance.h"
#include "video_core/renderer_vulkan/vk_render_manager.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"
#include "video_core/renderer_vulkan/vk_screen_upscaler.h"
#include "video_core/renderer_vulkan/vk_shader_util.h"
#include "video_core/renderer_vulkan/vk_texture_runtime.h"

#include <vk_mem_alloc.h>

#include "video_core/host_shaders/full_screen_triangle_vert.h"
#include "video_core/host_shaders/upscaling/fsr_easu_frag.h"
#include "video_core/host_shaders/upscaling/fsr_rcas_frag.h"
#include "video_core/host_shaders/upscaling/nis_frag.h"

namespace Vulkan {

using VideoCore::UpscalerPass;
using VideoCore::UpscalerShader;
using VideoCore::UpscalerUniforms;

namespace {

constexpr vk::Format IMAGE_FORMAT = vk::Format::eR8G8B8A8Unorm;

/// Number of resets after which an unused image is freed
constexpr u32 MAX_UNUSED_RESETS = 30;

constexpr std::array<vk::DescriptorSetLayoutBinding, 2> BINDINGS = {{
    {0, vk::DescriptorType::eCombinedImageSampler, 1, vk::ShaderStageFlagBits::eFragment},
    {1, vk::DescriptorType::eUniformBuffer, 1, vk::ShaderStageFlagBits::eFragment},
}};

constexpr vk::PushConstantRange PUSH_CONSTANT_RANGE{
    .stageFlags = vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment,
    .offset = 0,
    .size = sizeof(UpscalerUniforms),
};

constexpr vk::ImageSubresourceRange COLOR_RANGE{
    .aspectMask = vk::ImageAspectFlagBits::eColor,
    .baseMipLevel = 0,
    .levelCount = 1,
    .baseArrayLayer = 0,
    .layerCount = 1,
};

std::string_view GetShaderCode(UpscalerShader shader) {
    switch (shader) {
    case UpscalerShader::FsrEasu:
        return HostShaders::FSR_EASU_FRAG;
    case UpscalerShader::FsrRcas:
        return HostShaders::FSR_RCAS_FRAG;
    case UpscalerShader::Nis:
        return HostShaders::NIS_FRAG;
    default:
        UNREACHABLE();
    }
}

} // Anonymous namespace

struct ScreenUpscaler::Image {
    explicit Image(const Instance& instance) : handle{instance} {}

    Handle handle;
    u64 tick{};
    u32 unused_resets{};
    bool in_use{};
};

ScreenUpscaler::ScreenUpscaler(const Instance& instance_, Scheduler& scheduler_,
                               RenderManager& renderpass_cache_,
                               DescriptorUpdateQueue& update_queue_)
    : instance{instance_}, scheduler{scheduler_}, renderpass_cache{renderpass_cache_},
      update_queue{update_queue_},
      descriptor_heap{instance, scheduler.GetMasterSemaphore(), BINDINGS, 32} {
    const vk::Device device = instance.GetDevice();

    const auto set_layout = descriptor_heap.Layout();
    pipeline_layout = device.createPipelineLayoutUnique({
        .setLayoutCount = 1,
        .pSetLayouts = &set_layout,
        .pushConstantRangeCount = 1,
        .pPushConstantRanges = &PUSH_CONSTANT_RANGE,
    });

    const vk::AttachmentDescription attachment = {
        .format = IMAGE_FORMAT,
        .samples = vk::SampleCountFlagBits::e1,
        .loadOp = vk::AttachmentLoadOp::eDontCare,
        .storeOp = vk::AttachmentStoreOp::eStore,
        .stencilLoadOp = vk::AttachmentLoadOp::eDontCare,
        .stencilStoreOp = vk::AttachmentStoreOp::eDontCare,
        .initialLayout = vk::ImageLayout::eGeneral,
        .finalLayout = vk::ImageLayout::eGeneral,
    };
    const vk::AttachmentReference attachment_ref = {
        .attachment = 0,
        .layout = vk::ImageLayout::eGeneral,
    };
    const vk::SubpassDescription subpass = {
        .pipelineBindPoint = vk::PipelineBindPoint::eGraphics,
        .colorAttachmentCount = 1,
        .pColorAttachments = &attachment_ref,
    };
    renderpass = device.createRenderPassUnique({
        .attachmentCount = 1,
        .pAttachments = &attachment,
        .subpassCount = 1,
        .pSubpasses = &subpass,
    });

    sampler = device.createSamplerUnique({
        .magFilter = vk::Filter::eLinear,
        .minFilter = vk::Filter::eLinear,
        .mipmapMode = vk::SamplerMipmapMode::eNearest,
        .addressModeU = vk::SamplerAddressMode::eClampToEdge,
        .addressModeV = vk::SamplerAddressMode::eClampToEdge,
        .addressModeW = vk::SamplerAddressMode::eClampToEdge,
    });

    vertex_shader = vk::UniqueShaderModule{
        Compile(HostShaders::FULL_SCREEN_TRIANGLE_VERT, vk::ShaderStageFlagBits::eVertex, device),
        device};

    const VkBufferCreateInfo buffer_info = {
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = sizeof(VideoCore::NIS_COEFFICIENTS),
        .usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
    };
    const VmaAllocationCreateInfo alloc_create_info = {
        .flags = VMA_ALLOCATION_CREATE_MAPPED_BIT |
                 VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT,
        .usage = VMA_MEMORY_USAGE_AUTO,
    };
    VkBuffer buffer{};
    VmaAllocationInfo alloc_info{};
    const VkResult result =
        vmaCreateBuffer(instance.GetAllocator(), &buffer_info, &alloc_create_info, &buffer,
                        &coefficient_allocation, &alloc_info);
    ASSERT_MSG(result == VK_SUCCESS, "Failed allocating buffer with error {}", result);
    std::memcpy(alloc_info.pMappedData, VideoCore::NIS_COEFFICIENTS.data(),
                sizeof(VideoCore::NIS_COEFFICIENTS));
    vmaFlushAllocation(instance.GetAllocator(), coefficient_allocation, 0, VK_WHOLE_SIZE);
    coefficient_buffer = vk::Buffer{buffer};
}

ScreenUpscaler::~ScreenUpscaler() {
    vmaDestroyBuffer(instance.GetAllocator(), coefficient_buffer, coefficient_allocation);
}

void ScreenUpscaler::Reset() {
    for (const auto& image : images) {
        image->unused_resets = image->in_use ? 0 : image->unused_resets + 1;
        image->in_use = false;
    }
    std::erase_if(images, [this](const auto& image) {
        return image->unused_resets > MAX_UNUSED_RESETS && scheduler.IsFree(image->tick);
    });
}

vk::ImageView ScreenUpscaler::Upscale(vk::ImageView source, const Common::Rectangle<u32>& src_rect,
                                      u32 width, u32 height) {
    if (std::max(width, height) > instance.MaxImageDimension2D()) {
        return {};
    }

    const auto passes =
        VideoCore::GetUpscalerPasses(Settings::values.screen_upscaler.GetValue(), src_rect, width,
                                     height, Settings::values.upscaler_sharpness.GetValue());
    if (passes.empty()) {
        return {};
    }

    renderpass_cache.EndRendering();
    scheduler.MakeDirty(StateFlags::Pipeline);

    Image* previous{};
    for (const auto& pass : passes) {
        Image& target = AcquireImage(width, height);
        Draw(pass, source, target);
        // Only the last image is read later
        if (previous) {
            previous->in_use = false;
        }
        source = target.handle.image_views[ViewType::Sample];
        previous = &target;
    }
    return source;
}

ScreenUpscaler::Image& ScreenUpscaler::AcquireImage(u32 width, u32 height) {
    const auto it = std::find_if(images.begin(), images.end(), [&](const auto& image) {
        return !image->in_use && image->handle.width == width && image->handle.height == height;
    });
    if (it != images.end()) {
        (*it)->in_use = true;
        (*it)->tick = scheduler.CurrentTick();
        return **it;
    }

    Image& image = *images.emplace_back(std::make_unique<Image>(instance));
    image.in_use = true;
    image.tick = scheduler.CurrentTick();
    image.handle.Create(width, height, 1, VideoCore::TextureType::Texture2D, IMAGE_FORMAT,
                        vk::SampleCountFlagBits::e1,
                        vk::ImageUsageFlagBits::eColorAttachment | vk::ImageUsageFlagBits::eSampled,
                        {}, vk::ImageAspectFlagBits::eColor, false, "Upscaled screen");
    image.handle.framebuffer = instance.GetDevice().createFramebuffer({
        .renderPass = *renderpass,
        .attachmentCount = 1,
        .pAttachments = &image.handle.image_views[ViewType::Sample],
        .width = width,
        .height = height,
        .layers = 1,
    });
    return image;
}

void ScreenUpscaler::Draw(const UpscalerPass& pass, vk::ImageView source, const Image& target) {
    const auto descriptor_set = descriptor_heap.Commit();
    update_queue.AddImageSampler(descriptor_set, 0, 0, source, *sampler);
    update_queue.AddBuffer(descriptor_set, 1, coefficient_buffer, 0, VK_WHOLE_SIZE,
                           vk::DescriptorType::eUniformBuffer);

    scheduler.Record([pipeline = GetPipeline(pass.shader), layout = *pipeline_layout,
                      renderpass = *renderpass, descriptor_set, uniforms = pass.uniforms,
                      image = target.handle.image, framebuffer = target.handle.framebuffer,
                      width = target.handle.width,
                      height = target.handle.height](vk::CommandBuffer cmdbuf) {
        const vk::Rect2D area = {
            .offset = {0, 0},
            .extent = {width, height},
        };
        const vk::Viewport viewport = {
            .x = 0.0f,
            .y = 0.0f,
            .width = static_cast<f32>(width),
            .height = static_cast<f32>(height),
            .minDepth = 0.0f,
            .maxDepth = 1.0f,
        };

        // The previous content is not needed, but earlier commands can still be reading it
        const vk::ImageMemoryBarrier pre_barrier = {
            .srcAccessMask = vk::AccessFlagBits::eColorAttachmentWrite,
            .dstAccessMask = vk::AccessFlagBits::eColorAttachmentWrite,
            .oldLayout = vk::ImageLayout::eUndefined,
            .newLayout = vk::ImageLayout::eGeneral,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = image,
            .subresourceRange = COLOR_RANGE,
        };
        const vk::ImageMemoryBarrier post_barrier = {
            .srcAccessMask = vk::AccessFlagBits::eColorAttachmentWrite,
            .dstAccessMask = vk::AccessFlagBits::eShaderRead,
            .oldLayout = vk::ImageLayout::eGeneral,
            .newLayout = vk::ImageLayout::eGeneral,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = image,
            .subresourceRange = COLOR_RANGE,
        };

        cmdbuf.pipelineBarrier(vk::PipelineStageFlagBits::eFragmentShader |
                                   vk::PipelineStageFlagBits::eColorAttachmentOutput,
                               vk::PipelineStageFlagBits::eColorAttachmentOutput, {}, {}, {},
                               pre_barrier);
        cmdbuf.beginRenderPass(
            {
                .renderPass = renderpass,
                .framebuffer = framebuffer,
                .renderArea = area,
            },
            vk::SubpassContents::eInline);
        cmdbuf.setViewport(0, viewport);
        cmdbuf.setScissor(0, area);
        cmdbuf.bindPipeline(vk::PipelineBindPoint::eGraphics, pipeline);
        cmdbuf.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, layout, 0, descriptor_set, {});
        cmdbuf.pushConstants(layout, PUSH_CONSTANT_RANGE.stageFlags, PUSH_CONSTANT_RANGE.offset,
                             PUSH_CONSTANT_RANGE.size, &uniforms);
        cmdbuf.draw(3, 1, 0, 0);
        cmdbuf.endRenderPass();
        cmdbuf.pipelineBarrier(vk::PipelineStageFlagBits::eColorAttachmentOutput,
                               vk::PipelineStageFlagBits::eFragmentShader, {}, {}, {},
                               post_barrier);
    });
}

vk::Pipeline ScreenUpscaler::GetPipeline(UpscalerShader shader) {
    auto& pipeline = pipelines[static_cast<std::size_t>(shader)];
    if (pipeline) {
        return *pipeline;
    }

    const vk::Device device = instance.GetDevice();
    const vk::UniqueShaderModule fragment_shader{
        Compile(GetShaderCode(shader), vk::ShaderStageFlagBits::eFragment, device), device};
    const std::array stages = {
        vk::PipelineShaderStageCreateInfo{
            .stage = vk::ShaderStageFlagBits::eVertex,
            .module = *vertex_shader,
            .pName = "main",
        },
        vk::PipelineShaderStageCreateInfo{
            .stage = vk::ShaderStageFlagBits::eFragment,
            .module = *fragment_shader,
            .pName = "main",
        },
    };
    const vk::PipelineVertexInputStateCreateInfo vertex_input_state{};
    const vk::PipelineInputAssemblyStateCreateInfo input_assembly_state = {
        .topology = vk::PrimitiveTopology::eTriangleList,
    };
    const vk::PipelineViewportStateCreateInfo viewport_state = {
        .viewportCount = 1,
        .scissorCount = 1,
    };
    const vk::PipelineRasterizationStateCreateInfo rasterization_state = {
        .polygonMode = vk::PolygonMode::eFill,
        .cullMode = vk::CullModeFlagBits::eNone,
        .lineWidth = 1.0f,
    };
    const vk::PipelineMultisampleStateCreateInfo multisample_state = {
        .rasterizationSamples = vk::SampleCountFlagBits::e1,
    };
    const vk::PipelineColorBlendAttachmentState blend_attachment = {
        .blendEnable = VK_FALSE,
        .colorWriteMask = vk::ColorComponentFlagBits::eR | vk::ColorComponentFlagBits::eG |
                          vk::ColorComponentFlagBits::eB | vk::ColorComponentFlagBits::eA,
    };
    const vk::PipelineColorBlendStateCreateInfo color_blend_state = {
        .attachmentCount = 1,
        .pAttachments = &blend_attachment,
    };
    const std::array dynamic_states = {
        vk::DynamicState::eViewport,
        vk::DynamicState::eScissor,
    };
    const vk::PipelineDynamicStateCreateInfo dynamic_state = {
        .dynamicStateCount = static_cast<u32>(dynamic_states.size()),
        .pDynamicStates = dynamic_states.data(),
    };

    auto [result, new_pipeline] =
        device.createGraphicsPipelineUnique({}, vk::GraphicsPipelineCreateInfo{
                                                    .stageCount = static_cast<u32>(stages.size()),
                                                    .pStages = stages.data(),
                                                    .pVertexInputState = &vertex_input_state,
                                                    .pInputAssemblyState = &input_assembly_state,
                                                    .pViewportState = &viewport_state,
                                                    .pRasterizationState = &rasterization_state,
                                                    .pMultisampleState = &multisample_state,
                                                    .pColorBlendState = &color_blend_state,
                                                    .pDynamicState = &dynamic_state,
                                                    .layout = *pipeline_layout,
                                                    .renderPass = *renderpass,
                                                });
    ASSERT_MSG(result == vk::Result::eSuccess, "Unable to build the upscaler pipeline");
    pipeline = std::move(new_pipeline);
    return *pipeline;
}

} // namespace Vulkan
