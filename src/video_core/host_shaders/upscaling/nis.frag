// Copyright(c) 2022 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
// SPDX-License-Identifier: MIT
// Refer to the misc/licenses/nis.txt file included.

// NVIDIA Image Scaling: scales up and sharpens in a single pass.
// Same math as NVScaler() in NIS_Scaler.h, for images in SDR. The original is a compute shader that
// shares the luma and the edges between the pixels of a block. This one works on each pixel alone,
// so that it also runs where only fragment shaders are available.

//? #version 430

precision highp float;
precision highp int;

layout(location = 0) out vec4 frag_color;

layout(binding = 0) uniform highp sampler2D source;

#ifdef VULKAN
#define BEGIN_PUSH_CONSTANTS layout(push_constant) uniform PushConstants {
#define END_PUSH_CONSTANTS };
#define UNIFORM(n, o) layout(offset = o)
layout(set = 0, binding = 1, std140) uniform Coefficients {
#else // if OpenGL
#define BEGIN_PUSH_CONSTANTS
#define END_PUSH_CONSTANTS
#define UNIFORM(n, o) layout(location = n) uniform
layout(binding = 3, std140) uniform Coefficients {
#endif
    // For each of the 64 phases, 6 factors to scale followed by 6 factors to sharpen
    vec4 coefficients[64 * 3];
};

BEGIN_PUSH_CONSTANTS
UNIFORM(2, 16) vec4 src_rect;  // Position and size in texels of the image in the source texture
UNIFORM(3, 32) vec4 params;    // xy: size of the source / size of the output
UNIFORM(4, 48) vec4 sharpness; // Minimum and scale of the strength, minimum and scale of the limit
END_PUSH_CONSTANTS

const float DETECT_RATIO = 2.0 * 1127.0 / 1024.0;
const float DETECT_THRESHOLD = 64.0 / 1024.0;
const float MIN_CONTRAST_RATIO = 2.0;
const float MAX_CONTRAST_RATIO = 10.0;
const float RATIO_NORM = 1.0 / (MAX_CONTRAST_RATIO - MIN_CONTRAST_RATIO);
const float SHARP_START_Y = 0.45;
const float SHARP_END_Y = 0.9;
const float SHARP_SCALE_Y = 1.0 / (SHARP_END_Y - SHARP_START_Y);
const float EPSILON = 1.0 / 255.0;
const int PHASE_COUNT = 64;

// Luma of the 6x6 texels around the pixel, in rows. The pixel is between the texels 2 and 3.
float p[36];

#define P(y, x) p[(y) * 6 + (x)]

float Luma(vec3 color) {
    return dot(color, vec3(0.2126, 0.7152, 0.0722));
}

float Saturate(float x) {
    return clamp(x, 0.0, 1.0);
}

// Weights of the edges at 0, 90, 45 and 135 degrees, in the 3x3 texels that start at (y, x)
vec4 GetEdge(int y, int x) {
    float p00 = P(y, x);
    float p01 = P(y, x + 1);
    float p02 = P(y, x + 2);
    float p10 = P(y + 1, x);
    float p12 = P(y + 1, x + 2);
    float p20 = P(y + 2, x);
    float p21 = P(y + 2, x + 1);
    float p22 = P(y + 2, x + 2);

    float g_0 = abs(p00 + p01 + p02 - p20 - p21 - p22);
    float g_45 = abs(p10 + p00 + p01 - p21 - p22 - p12);
    float g_90 = abs(p00 + p10 + p20 - p02 - p12 - p22);
    float g_135 = abs(p10 + p20 + p21 - p01 - p02 - p12);

    float g_0_90_max = max(g_0, g_90);
    float g_0_90_min = min(g_0, g_90);
    float g_45_135_max = max(g_45, g_135);
    float g_45_135_min = min(g_45, g_135);
    float g_sum = g_0_90_max + g_45_135_max;
    if (g_sum == 0.0) {
        return vec4(0.0);
    }

    bool c_0_90 = g_0_90_max > g_0_90_min * DETECT_RATIO && g_0_90_max > DETECT_THRESHOLD &&
                  g_0_90_max > g_45_135_min;
    bool c_45_135 = g_45_135_max > g_45_135_min * DETECT_RATIO &&
                    g_45_135_max > DETECT_THRESHOLD && g_45_135_max > g_0_90_min;

    float e_0_90 = min(g_0_90_max / g_sum, 1.0);
    float f_0_90 = c_0_90 ? (c_45_135 ? e_0_90 : 1.0) : 0.0;
    float f_45_135 = c_45_135 ? (c_0_90 ? 1.0 - e_0_90 : 1.0) : 0.0;
    bool is_0 = g_0_90_max == g_0;
    bool is_45 = g_45_135_max == g_45;
    return vec4(is_0 ? f_0_90 : 0.0, is_0 ? 0.0 : f_0_90, is_45 ? f_45_135 : 0.0,
                is_45 ? 0.0 : f_45_135);
}

// Reduces the sharpening where the contrast is only on one side, to avoid ringing
float CalcLTI(float p0, float p1, float p2, float p3, float p4, float p5, int phase) {
    bool selector = phase <= PHASE_COUNT / 2;
    float sel = selector ? p0 : p3;
    float a_min = min(min(p1, p2), sel);
    float a_max = max(max(p1, p2), sel);
    sel = selector ? p2 : p5;
    float b_min = min(min(p3, p4), sel);
    float b_max = max(max(p3, p4), sel);

    float a_cont = a_max - a_min;
    float b_cont = b_max - b_min;

    float cont_ratio = max(a_cont, b_cont) / (min(a_cont, b_cont) + EPSILON);
    return 1.0 - Saturate((cont_ratio - MIN_CONTRAST_RATIO) * RATIO_NORM);
}

// Scales and sharpens in one direction
float EvalPoly6(float p0, float p1, float p2, float p3, float p4, float p5, int phase) {
    vec4 c0 = coefficients[phase * 3];
    vec4 c1 = coefficients[phase * 3 + 1];
    vec4 c2 = coefficients[phase * 3 + 2];
    float y = dot(c0, vec4(p0, p1, p2, p3)) + dot(c1.xy, vec2(p4, p5));
    float y_usm = dot(c1.zw, vec2(p0, p1)) + dot(c2, vec4(p2, p3, p4, p5));

    // Sharpen and limit as a function of luma
    float y_scale = 1.0 - Saturate((y - SHARP_START_Y) * SHARP_SCALE_Y);
    y_usm *= y_scale * sharpness.y + sharpness.x;
    float limit = (y_scale * sharpness.w + sharpness.z) * y;
    y_usm = min(limit, max(-limit, y_usm));
    y_usm *= CalcLTI(p0, p1, p2, p3, p4, p5, phase);

    return y + y_usm;
}

// Scales in both directions
float FilterNormal(int phase_x, int phase_y) {
    vec4 x0 = coefficients[phase_x * 3];
    vec2 x1 = coefficients[phase_x * 3 + 1].xy;
    vec4 y0 = coefficients[phase_y * 3];
    vec2 y1 = coefficients[phase_y * 3 + 1].xy;
    float rows[6];
    for (int i = 0; i < 6; i++) {
        rows[i] = dot(x0, vec4(P(i, 0), P(i, 1), P(i, 2), P(i, 3))) + dot(x1, vec2(P(i, 4), P(i, 5)));
    }
    return dot(y0, vec4(rows[0], rows[1], rows[2], rows[3])) + dot(y1, vec2(rows[4], rows[5]));
}

float AddDirFilters(vec2 phase, ivec2 phase_int, vec4 w) {
    float f = 0.0;
    if (w.x > 0.0) {
        // 0 degrees
        f += EvalPoly6(mix(P(0, 2), P(0, 3), phase.x), mix(P(1, 2), P(1, 3), phase.x),
                       mix(P(2, 2), P(2, 3), phase.x), mix(P(3, 2), P(3, 3), phase.x),
                       mix(P(4, 2), P(4, 3), phase.x), mix(P(5, 2), P(5, 3), phase.x),
                       phase_int.y) *
             w.x;
    }
    if (w.y > 0.0) {
        // 90 degrees
        f += EvalPoly6(mix(P(2, 0), P(3, 0), phase.y), mix(P(2, 1), P(3, 1), phase.y),
                       mix(P(2, 2), P(3, 2), phase.y), mix(P(2, 3), P(3, 3), phase.y),
                       mix(P(2, 4), P(3, 4), phase.y), mix(P(2, 5), P(3, 5), phase.y),
                       phase_int.x) *
             w.y;
    }
    if (w.z > 0.0) {
        // 45 degrees
        float b = 0.5 + 0.5 * (phase.x - phase.y);
        float t1 = mix(P(2, 1), P(1, 2), b);
        float t3 = mix(P(3, 2), P(2, 3), b);
        float t5 = mix(P(4, 3), P(3, 4), b);
        b -= 0.5;
        bool side = b >= 0.0;
        b = abs(b);
        float t0 = mix(P(1, 1), side ? P(0, 2) : P(2, 0), b);
        float t2 = mix(P(2, 2), side ? P(1, 3) : P(3, 1), b);
        float t4 = mix(P(3, 3), side ? P(2, 4) : P(4, 2), b);
        float t6 = mix(P(4, 4), side ? P(3, 5) : P(5, 3), b);

        float q = phase.x + phase.y;
        if (q >= 1.0) {
            f += EvalPoly6(t1, t2, t3, t4, t5, t6, int((q - 1.0) * 64.0)) * w.z;
        } else {
            f += EvalPoly6(t0, t1, t2, t3, t4, t5, int(q * 64.0)) * w.z;
        }
    }
    if (w.w > 0.0) {
        // 135 degrees
        float b = 0.5 * (phase.x + phase.y);
        float t1 = mix(P(3, 1), P(4, 2), b);
        float t3 = mix(P(2, 2), P(3, 3), b);
        float t5 = mix(P(1, 3), P(2, 4), b);
        b -= 0.5;
        bool side = b >= 0.0;
        b = abs(b);
        float t0 = mix(P(4, 1), side ? P(5, 2) : P(3, 0), b);
        float t2 = mix(P(3, 2), side ? P(4, 3) : P(2, 1), b);
        float t4 = mix(P(2, 3), side ? P(3, 4) : P(1, 2), b);
        float t6 = mix(P(1, 4), side ? P(2, 5) : P(0, 3), b);

        float q = 1.0 + (phase.x - phase.y);
        if (q >= 1.0) {
            f += EvalPoly6(t1, t2, t3, t4, t5, t6, int((q - 1.0) * 64.0)) * w.w;
        } else {
            f += EvalPoly6(t0, t1, t2, t3, t4, t5, int(q * 64.0)) * w.w;
        }
    }
    return f;
}

void main() {
    vec2 position = gl_FragCoord.xy * params.xy;
    vec2 center = floor(position - 0.5);
    vec2 phase = position - 0.5 - center;
    ivec2 phase_int = ivec2(phase * float(PHASE_COUNT));

    ivec2 origin = ivec2(src_rect.xy);
    ivec2 last = ivec2(src_rect.zw) - 1;
    ivec2 first = ivec2(center) - 2;
    for (int i = 0; i < 36; i++) {
        ivec2 texel = clamp(first + ivec2(i % 6, i / 6), ivec2(0), last);
        p[i] = Luma(texelFetch(source, origin + texel, 0).rgb);
    }

    // The edges are found around the 4 nearest texels
    vec4 w = mix(mix(GetEdge(1, 1), GetEdge(1, 2), phase.x),
                 mix(GetEdge(2, 1), GetEdge(2, 2), phase.x), phase.y);

    // The luma mixes filters that follow the edges with a normal one
    float luma = FilterNormal(phase_int.x, phase_int.y) * (1.0 - w.x - w.y - w.z - w.w);
    luma += AddDirFilters(phase, phase_int, w);

    // The chroma is bilinear
    vec2 coord = src_rect.xy + clamp(position, vec2(0.5), src_rect.zw - 0.5);
    vec3 color = textureLod(source, coord / vec2(textureSize(source, 0)), 0.0).rgb;
    frag_color = vec4(color + (luma - Luma(color)), 1.0);
}
