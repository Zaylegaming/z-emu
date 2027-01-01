// Copyright 2026 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <array>
#include <vector>

#include "common/common_types.h"
#include "common/math_util.h"
#include "video_core/renderer_opengl/gl_resource_manager.h"
#include "video_core/renderer_opengl/gl_state.h"
#include "video_core/screen_upscaling.h"

namespace OpenGL {

/// Scales the images of the 3DS screens with AMD FSR 1.0 or NVIDIA Image Scaling
class ScreenUpscaler {
public:
    explicit ScreenUpscaler();
    ~ScreenUpscaler();

    /// Starts a new set of screens. The textures returned before this can be overwritten.
    void Reset();

    /**
     * Draws a part of a texture in a texture of the given size, as chosen in the settings.
     * Changes the viewport without restoring it.
     * @returns The texture, or 0 when the screen has to be drawn as is
     */
    GLuint Upscale(GLuint source, const Common::Rectangle<u32>& src_rect, u32 width, u32 height);

private:
    struct Image {
        OGLTexture texture;
        OGLFramebuffer framebuffer;
        u32 width{};
        u32 height{};
        u32 unused_resets{};
        bool in_use{};
    };

    /// Returns the index of an image that nothing uses since the last reset, creating it if needed
    std::size_t AcquireImage(u32 width, u32 height);

    GLuint GetProgram(VideoCore::UpscalerShader shader);

private:
    OpenGLState state;
    OGLVertexArray vertex_array;
    OGLSampler sampler;
    OGLBuffer coefficient_buffer;
    std::array<OGLProgram, static_cast<std::size_t>(VideoCore::UpscalerShader::Count)> programs;
    std::vector<Image> images;
    u32 max_texture_size{};
};

} // namespace OpenGL
