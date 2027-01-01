// Copyright (c) 2021 Advanced Micro Devices, Inc. All rights reserved.
// SPDX-License-Identifier: MIT
// Refer to the misc/licenses/fsr.txt file included.

// Second pass of AMD FidelityFX Super Resolution 1.0: robust contrast-adaptive sharpening (RCAS).
// Same math as FsrRcasF() in ffx_fsr1.h.

//? #version 430

precision highp float;
precision highp int;

layout(location = 0) out vec4 frag_color;

layout(binding = 0) uniform highp sampler2D source;

#ifdef VULKAN
#define BEGIN_PUSH_CONSTANTS layout(push_constant) uniform PushConstants {
#define END_PUSH_CONSTANTS };
#define UNIFORM(n, o) layout(offset = o)
#else // if OpenGL
#define BEGIN_PUSH_CONSTANTS
#define END_PUSH_CONSTANTS
#define UNIFORM(n, o) layout(location = n) uniform
#endif

BEGIN_PUSH_CONSTANTS
UNIFORM(2, 16) vec4 src_rect; // Position and size in texels of the image in the source texture
UNIFORM(3, 32) vec4 params;   // z: strength between 0 and 1
END_PUSH_CONSTANTS

// This is set at the limit of providing unnatural results for sharpening
#define RCAS_LIMIT (0.25 - (1.0 / 16.0))

vec3 Fetch(ivec2 position) {
    ivec2 origin = ivec2(src_rect.xy);
    ivec2 last = ivec2(src_rect.zw) - 1;
    return texelFetch(source, origin + clamp(position, ivec2(0), last), 0).rgb;
}

void main() {
    //    b
    //  d e f
    //    h
    ivec2 position = ivec2(gl_FragCoord.xy);
    vec3 b = Fetch(position + ivec2(0, -1));
    vec3 d = Fetch(position + ivec2(-1, 0));
    vec3 e = Fetch(position);
    vec3 f = Fetch(position + ivec2(1, 0));
    vec3 h = Fetch(position + ivec2(0, 1));

    // Minimum and maximum of the ring
    vec3 min4 = min(min(b, d), min(f, h));
    vec3 max4 = max(max(b, d), max(f, h));

    // Strongest negative lobe that does not clip. A ring that is all black or all white in a channel
    // does not limit it. The original leaves these to divisions by 0.
    vec3 hit_min = mix(vec3(1.0), min(min4, e) / max(4.0 * max4, vec3(1.0 / 32768.0)),
                       greaterThan(max4, vec3(0.0)));
    vec3 hit_max = mix(vec3(-1.0), (1.0 - max(max4, e)) / min(4.0 * min4 - 4.0, vec3(-1.0 / 32768.0)),
                       lessThan(min4, vec3(1.0)));
    vec3 lobe_rgb = max(-hit_min, hit_max);
    float lobe =
        max(-RCAS_LIMIT, min(max(max(lobe_rgb.r, lobe_rgb.g), lobe_rgb.b), 0.0)) * params.z;

    // Resolve
    frag_color = vec4((lobe * (b + d + f + h) + e) / (4.0 * lobe + 1.0), 1.0);
}
