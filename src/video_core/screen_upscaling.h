// Copyright 2026 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <array>
#include <boost/container/static_vector.hpp>

#include "common/common_types.h"
#include "common/math_util.h"

namespace Settings {
enum class ScreenUpscaler : u32;
}

namespace VideoCore {

enum class UpscalerShader : u32 {
    FsrEasu,
    FsrRcas,
    Nis,
    Count,
};

/// Uniforms of the shaders in host_shaders/upscaling, in the layout of their push constants
struct UpscalerUniforms {
    std::array<f32, 2> tex_scale{1.f, 1.f};
    std::array<f32, 2> tex_offset{0.f, 0.f};
    /// Position and size in texels of the image in the source texture
    std::array<f32, 4> src_rect{};
    /// Size of the source divided by the size of the output, then strength of the sharpening of FSR
    std::array<f32, 4> params{};
    /// Minimum and scale of the strength, minimum and scale of the limit of the sharpening of NIS
    std::array<f32, 4> sharpness{};
};
static_assert(sizeof(UpscalerUniforms) == 64);

/// Draws an image of the size of the output
struct UpscalerPass {
    UpscalerShader shader;
    UpscalerUniforms uniforms;
};

using UpscalerPasses = boost::container::static_vector<UpscalerPass, 2>;

/// Factors of the filters of NVIDIA Image Scaling: 6 to scale and 6 to sharpen for each phase
using NisCoefficients = std::array<std::array<f32, 12>, 64>;
extern const NisCoefficients NIS_COEFFICIENTS;

/**
 * Returns the passes that scale a part of a texture up to the given size. The first one reads the
 * source, the second one reads the output of the first one.
 * @param src_rect Part of the texture to scale in texels, with bottom < top
 * @param sharpness Strength of the sharpening, between 0 and 100
 * @returns Nothing when the upscaler has no use, such as when the output is smaller than the source
 */
UpscalerPasses GetUpscalerPasses(Settings::ScreenUpscaler upscaler,
                                 const Common::Rectangle<u32>& src_rect, u32 width, u32 height,
                                 u32 sharpness);

} // namespace VideoCore
