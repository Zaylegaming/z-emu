// Copyright 2026 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <optional>

#include "common/assert.h"
#include "common/scope_exit.h"
#include "common/settings.h"
#include "video_core/renderer_opengl/gl_screen_upscaler.h"
#include "video_core/renderer_opengl/gl_vars.h"

#include "video_core/host_shaders/full_screen_triangle_vert.h"
#include "video_core/host_shaders/upscaling/fsr_easu_frag.h"
#include "video_core/host_shaders/upscaling/fsr_rcas_frag.h"
#include "video_core/host_shaders/upscaling/nis_frag.h"

namespace OpenGL {

using VideoCore::UpscalerShader;

namespace {

/// Number of resets after which an unused image is freed
constexpr u32 MAX_UNUSED_RESETS = 30;

/// Binding of the factors of NVIDIA Image Scaling, after the ones of the rasterizer
constexpr GLuint COEFFICIENT_BINDING = 3;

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

ScreenUpscaler::ScreenUpscaler() {
    const OpenGLState prev_state = OpenGLState::GetCurState();
    SCOPE_EXIT({ prev_state.Apply(); });

    vertex_array.Create();
    state.draw.vertex_array = vertex_array.handle;

    sampler.Create();
    glSamplerParameteri(sampler.handle, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glSamplerParameteri(sampler.handle, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glSamplerParameteri(sampler.handle, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glSamplerParameteri(sampler.handle, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    state.texture_units[0].sampler = sampler.handle;

    coefficient_buffer.Create();
    state.draw.uniform_buffer = coefficient_buffer.handle;
    state.Apply();
    glBufferData(GL_UNIFORM_BUFFER, sizeof(VideoCore::NIS_COEFFICIENTS),
                 VideoCore::NIS_COEFFICIENTS.data(), GL_STATIC_DRAW);

    GLint max_size{};
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_size);
    max_texture_size = static_cast<u32>(max_size);
}

ScreenUpscaler::~ScreenUpscaler() = default;

void ScreenUpscaler::Reset() {
    for (auto& image : images) {
        image.unused_resets = image.in_use ? 0 : image.unused_resets + 1;
        image.in_use = false;
    }
    std::erase_if(images,
                  [](const Image& image) { return image.unused_resets > MAX_UNUSED_RESETS; });
}

GLuint ScreenUpscaler::Upscale(GLuint source, const Common::Rectangle<u32>& src_rect, u32 width,
                               u32 height) {
    if (std::max(width, height) > max_texture_size) {
        return 0;
    }

    const auto passes =
        VideoCore::GetUpscalerPasses(Settings::values.screen_upscaler.GetValue(), src_rect, width,
                                     height, Settings::values.upscaler_sharpness.GetValue());
    if (passes.empty()) {
        return 0;
    }

    const OpenGLState prev_state = OpenGLState::GetCurState();
    SCOPE_EXIT({
        state.texture_units[0].texture_2d = 0;
        prev_state.Apply();
    });

    std::optional<std::size_t> previous;
    for (const auto& [shader, uniforms] : passes) {
        const std::size_t target = AcquireImage(width, height);

        state.texture_units[0].texture_2d = source;
        state.draw.draw_framebuffer = images[target].framebuffer.handle;
        state.draw.shader_program = GetProgram(shader);
        state.Apply();
        glViewport(0, 0, static_cast<GLsizei>(width), static_cast<GLsizei>(height));
        glUniform4fv(2, 1, uniforms.src_rect.data());
        glUniform4fv(3, 1, uniforms.params.data());
        if (shader == UpscalerShader::Nis) {
            glUniform4fv(4, 1, uniforms.sharpness.data());
            glBindBufferBase(GL_UNIFORM_BUFFER, COEFFICIENT_BINDING, coefficient_buffer.handle);
        }
        glDrawArrays(GL_TRIANGLES, 0, 3);

        // Only the last image is read later
        if (previous) {
            images[*previous].in_use = false;
        }
        source = images[target].texture.handle;
        previous = target;
    }
    return source;
}

std::size_t ScreenUpscaler::AcquireImage(u32 width, u32 height) {
    const auto it = std::find_if(images.begin(), images.end(), [&](const Image& image) {
        return !image.in_use && image.width == width && image.height == height;
    });
    if (it != images.end()) {
        it->in_use = true;
        return static_cast<std::size_t>(std::distance(images.begin(), it));
    }

    Image image{
        .width = width,
        .height = height,
        .in_use = true,
    };
    image.texture.Create();
    image.texture.Allocate(GL_TEXTURE_2D, 1, GL_RGBA8, static_cast<GLsizei>(width),
                           static_cast<GLsizei>(height));
    image.framebuffer.Create();
    state.draw.draw_framebuffer = image.framebuffer.handle;
    state.Apply();
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                           image.texture.handle, 0);
    images.push_back(std::move(image));
    return images.size() - 1;
}

GLuint ScreenUpscaler::GetProgram(UpscalerShader shader) {
    auto& program = programs[static_cast<std::size_t>(shader)];
    if (!program.handle) {
        program.Create(HostShaders::FULL_SCREEN_TRIANGLE_VERT, GetShaderCode(shader));
        glProgramUniform2f(program.handle, 0, 1.f, 1.f);
        glProgramUniform2f(program.handle, 1, 0.f, 0.f);
    }
    return program.handle;
}

} // namespace OpenGL
