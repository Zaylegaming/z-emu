// Copyright (c) 2021 Advanced Micro Devices, Inc. All rights reserved.
// SPDX-License-Identifier: MIT
// Refer to the misc/licenses/fsr.txt file included.

// First pass of AMD FidelityFX Super Resolution 1.0: edge-adaptive spatial upsampling (EASU).
// Same math as FsrEasuF() in ffx_fsr1.h. The 12 texels are read one by one instead of with
// textureGather(), so that they can be clamped to a part of the source texture.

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
UNIFORM(3, 32) vec4 params;   // xy: size of the source / size of the output
END_PUSH_CONSTANTS

// Approximations from ffx_a.h
float ApproxRcp(float a) {
    return uintBitsToFloat(0x7ef07ebbu - floatBitsToUint(a));
}

float ApproxRsqrt(float a) {
    return uintBitsToFloat(0x5f347d74u - (floatBitsToUint(a) >> 1u));
}

vec3 Fetch(ivec2 position) {
    ivec2 origin = ivec2(src_rect.xy);
    ivec2 last = ivec2(src_rect.zw) - 1;
    return texelFetch(source, origin + clamp(position, ivec2(0), last), 0).rgb;
}

// Luma times 2
float Luma(vec3 color) {
    return color.b * 0.5 + (color.r * 0.5 + color.g);
}

// Accumulates a tap
void Tap(inout vec3 color, inout float weight, vec2 offset, vec2 dir, vec2 len, float lob,
         float clp, vec3 texel) {
    // Rotate the offset by the direction, then apply the anisotropy
    vec2 v = vec2(dot(offset, dir), dot(offset, vec2(-dir.y, dir.x))) * len;
    // Limit to the window, as at the corners 2 taps can easily be outside
    float d2 = min(dot(v, v), clp);
    // Approximation of lanczos2 without sin(), rcp() or sqrt()
    float base = 2.0 / 5.0 * d2 - 1.0;
    float window = lob * d2 - 1.0;
    base *= base;
    window *= window;
    base = 25.0 / 16.0 * base - (25.0 / 16.0 - 1.0);
    float w = base * window;
    color += texel * w;
    weight += w;
}

// Accumulates the direction and the length of the edge
//    a
//  b c d
//    e
void Edge(inout vec2 dir, inout float len, float w, float a, float b, float c, float d, float e) {
    float dir_x = d - b;
    float len_x = ApproxRcp(max(abs(d - c), abs(c - b)));
    len_x = clamp(abs(dir_x) * len_x, 0.0, 1.0);
    float dir_y = e - a;
    float len_y = ApproxRcp(max(abs(e - c), abs(c - a)));
    len_y = clamp(abs(dir_y) * len_y, 0.0, 1.0);
    dir += vec2(dir_x, dir_y) * w;
    len += (len_x * len_x + len_y * len_y) * w;
}

void main() {
    vec2 pp = gl_FragCoord.xy * params.xy - 0.5;
    vec2 fp = floor(pp);
    pp -= fp;
    ivec2 f_pos = ivec2(fp);

    //    b c
    //  e f g h
    //  i j k l
    //    n o
    vec3 b = Fetch(f_pos + ivec2(0, -1));
    vec3 c = Fetch(f_pos + ivec2(1, -1));
    vec3 e = Fetch(f_pos + ivec2(-1, 0));
    vec3 f = Fetch(f_pos);
    vec3 g = Fetch(f_pos + ivec2(1, 0));
    vec3 h = Fetch(f_pos + ivec2(2, 0));
    vec3 i = Fetch(f_pos + ivec2(-1, 1));
    vec3 j = Fetch(f_pos + ivec2(0, 1));
    vec3 k = Fetch(f_pos + ivec2(1, 1));
    vec3 l = Fetch(f_pos + ivec2(2, 1));
    vec3 n = Fetch(f_pos + ivec2(0, 2));
    vec3 o = Fetch(f_pos + ivec2(1, 2));

    float bl = Luma(b);
    float cl = Luma(c);
    float el = Luma(e);
    float fl = Luma(f);
    float gl = Luma(g);
    float hl = Luma(h);
    float il = Luma(i);
    float jl = Luma(j);
    float kl = Luma(k);
    float ll = Luma(l);
    float nl = Luma(n);
    float ol = Luma(o);

    vec2 dir = vec2(0.0);
    float len = 0.0;
    Edge(dir, len, (1.0 - pp.x) * (1.0 - pp.y), bl, el, fl, gl, jl);
    Edge(dir, len, pp.x * (1.0 - pp.y), cl, fl, gl, hl, kl);
    Edge(dir, len, (1.0 - pp.x) * pp.y, fl, il, jl, kl, nl);
    Edge(dir, len, pp.x * pp.y, gl, jl, kl, ll, ol);

    // Normalize with an approximation, and clean up close to zero
    float dir_r = dot(dir, dir);
    bool zero = dir_r < 1.0 / 32768.0;
    dir_r = zero ? 1.0 : ApproxRsqrt(dir_r);
    dir.x = zero ? 1.0 : dir.x;
    dir *= dir_r;
    // Transform from {0 to 2} to {0 to 1} range, and shape with square
    len *= 0.5;
    len *= len;
    // Stretch the kernel {1.0 vertical or horizontal, to sqrt(2.0) on diagonal}
    float stretch = dot(dir, dir) * ApproxRcp(max(abs(dir.x), abs(dir.y)));
    // Anisotropic length after rotation
    vec2 len2 = vec2(1.0 + (stretch - 1.0) * len, 1.0 - 0.5 * len);
    // Based on the amount of edge, the window shifts from +/-{sqrt(2.0) to slightly beyond 2.0}
    float lob = 0.5 + ((1.0 / 4.0 - 0.04) - 0.5) * len;
    float clp = ApproxRcp(lob);

    // Limit to the 4 nearest texels, to remove the ringing
    vec3 min4 = min(min(f, g), min(j, k));
    vec3 max4 = max(max(f, g), max(j, k));

    vec3 color = vec3(0.0);
    float weight = 0.0;
    Tap(color, weight, vec2(0.0, -1.0) - pp, dir, len2, lob, clp, b);
    Tap(color, weight, vec2(1.0, -1.0) - pp, dir, len2, lob, clp, c);
    Tap(color, weight, vec2(-1.0, 1.0) - pp, dir, len2, lob, clp, i);
    Tap(color, weight, vec2(0.0, 1.0) - pp, dir, len2, lob, clp, j);
    Tap(color, weight, vec2(0.0, 0.0) - pp, dir, len2, lob, clp, f);
    Tap(color, weight, vec2(-1.0, 0.0) - pp, dir, len2, lob, clp, e);
    Tap(color, weight, vec2(1.0, 1.0) - pp, dir, len2, lob, clp, k);
    Tap(color, weight, vec2(2.0, 1.0) - pp, dir, len2, lob, clp, l);
    Tap(color, weight, vec2(2.0, 0.0) - pp, dir, len2, lob, clp, h);
    Tap(color, weight, vec2(1.0, 0.0) - pp, dir, len2, lob, clp, g);
    Tap(color, weight, vec2(1.0, 2.0) - pp, dir, len2, lob, clp, o);
    Tap(color, weight, vec2(0.0, 2.0) - pp, dir, len2, lob, clp, n);

    frag_color = vec4(min(max4, max(min4, color / weight)), 1.0);
}
