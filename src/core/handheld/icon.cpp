// Copyright 2026 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <cmath>
#include <cstring>
#include "core/handheld/icon.h"
#include "video_core/utils.h"

namespace Core {

namespace {

constexpr u32 SmallSize = 24;
constexpr u32 LargeSize = 48;

/// How many points are looked at in each direction to get the color of a pixel.
constexpr u32 SamplesPerPixel = 4;

struct Color {
    float r{};
    float g{};
    float b{};
};

constexpr Color FromRgb(u32 rgb) {
    return {static_cast<float>(rgb >> 16 & 0xFF) / 255.0f,
            static_cast<float>(rgb >> 8 & 0xFF) / 255.0f, static_cast<float>(rgb & 0xFF) / 255.0f};
}

constexpr Color White = FromRgb(0xFFFFFF);

/// Draws an icon from a function that returns the color of a point, given from 0 to 1.
template <typename Function>
void DrawIcon(u8* out, u32 size, const Function& get_color) {
    for (u32 y = 0; y < size; y++) {
        for (u32 x = 0; x < size; x++) {
            Color sum;
            for (u32 i = 0; i < SamplesPerPixel * SamplesPerPixel; i++) {
                const auto position = [size](u32 pixel, u32 sample) {
                    return (static_cast<float>(pixel) +
                            (static_cast<float>(sample) + 0.5f) / SamplesPerPixel) /
                           static_cast<float>(size);
                };
                const Color color =
                    get_color(position(x, i % SamplesPerPixel), position(y, i / SamplesPerPixel));
                sum.r += color.r;
                sum.g += color.g;
                sum.b += color.b;
            }
            const auto to_bits = [](float value, u32 max) {
                constexpr float samples = SamplesPerPixel * SamplesPerPixel;
                return static_cast<u32>(std::lround(value / samples * static_cast<float>(max)));
            };
            const u32 color =
                to_bits(sum.r, 31) << 11 | to_bits(sum.g, 63) << 5 | to_bits(sum.b, 31);

            // The icons of the 3DS are made of tiles, as its textures.
            u8* const pixel = out + VideoCore::GetMortonOffset(x, y, 2) + (y & ~7u) * size * 2;
            pixel[0] = static_cast<u8>(color);
            pixel[1] = static_cast<u8>(color >> 8);
        }
    }
}

template <typename Function>
void DrawIcons(Loader::SMDH& smdh, const Function& get_color) {
    DrawIcon(smdh.small_icon.data(), SmallSize, get_color);
    DrawIcon(smdh.large_icon.data(), LargeSize, get_color);
}

struct Point {
    float x;
    float y;
};

/// Whether a point is in a rectangle with round corners.
bool IsInRectangle(Point point, Point center, Point half_size, float radius) {
    const float dx = std::max(std::abs(point.x - center.x) - half_size.x + radius, 0.0f);
    const float dy = std::max(std::abs(point.y - center.y) - half_size.y + radius, 0.0f);
    return dx * dx + dy * dy <= radius * radius;
}

bool IsInCircle(Point point, Point center, float radius) {
    return IsInRectangle(point, center, {radius, radius}, radius);
}

bool IsInCross(Point point, Point center, float half_size) {
    const float thin = half_size * 0.38f;
    return IsInRectangle(point, center, {half_size, thin}, 0.0f) ||
           IsInRectangle(point, center, {thin, half_size}, 0.0f);
}

constexpr Color GbaBackground = FromRgb(0xE9E6F7);
constexpr Color GbaBody = FromRgb(0x5B4FA8);
constexpr Color GbaBezel = FromRgb(0x2B2740);
constexpr Color GbaScreen = FromRgb(0x9FD8C0);
constexpr Color GbaButtons = FromRgb(0xD9D5EE);

Color DrawGba(Point point) {
    if (IsInRectangle(point, {0.5f, 0.485f}, {0.17f, 0.115f}, 0.0f)) {
        return GbaScreen;
    }
    if (IsInRectangle(point, {0.5f, 0.49f}, {0.215f, 0.17f}, 0.03f)) {
        return GbaBezel;
    }
    if (IsInCross(point, {0.165f, 0.46f}, 0.07f) || IsInCircle(point, {0.80f, 0.50f}, 0.04f) ||
        IsInCircle(point, {0.885f, 0.44f}, 0.04f)) {
        return GbaButtons;
    }
    if (IsInRectangle(point, {0.5f, 0.5f}, {0.46f, 0.25f}, 0.17f)) {
        return GbaBody;
    }
    return GbaBackground;
}

constexpr Color NdsBackground = FromRgb(0xE6EEF4);
constexpr Color NdsBody = FromRgb(0x8E9BA8);
constexpr Color NdsHinge = FromRgb(0x5F6B77);
constexpr Color NdsBezel = FromRgb(0x2A3036);
constexpr Color NdsScreen = FromRgb(0xA9D3EE);
constexpr Color NdsButtons = FromRgb(0xEDF2F6);

Color DrawNds(Point point) {
    constexpr Point TopScreen{0.5f, 0.27f};
    constexpr Point BottomScreen{0.5f, 0.72f};
    constexpr Point ScreenSize{0.165f, 0.125f};
    constexpr Point BezelSize{0.2f, 0.16f};
    if (IsInRectangle(point, TopScreen, ScreenSize, 0.0f) ||
        IsInRectangle(point, BottomScreen, ScreenSize, 0.0f)) {
        return NdsScreen;
    }
    if (IsInRectangle(point, TopScreen, BezelSize, 0.02f) ||
        IsInRectangle(point, BottomScreen, BezelSize, 0.02f)) {
        return NdsBezel;
    }
    if (IsInCross(point, {0.18f, 0.70f}, 0.065f) || IsInCircle(point, {0.82f, 0.64f}, 0.028f) ||
        IsInCircle(point, {0.82f, 0.76f}, 0.028f) || IsInCircle(point, {0.76f, 0.70f}, 0.028f) ||
        IsInCircle(point, {0.88f, 0.70f}, 0.028f)) {
        return NdsButtons;
    }
    if (IsInRectangle(point, {0.5f, 0.495f}, {0.40f, 0.03f}, 0.02f)) {
        return NdsHinge;
    }
    if (IsInRectangle(point, {0.5f, 0.27f}, {0.44f, 0.215f}, 0.06f) ||
        IsInRectangle(point, {0.5f, 0.72f}, {0.44f, 0.215f}, 0.06f)) {
        return NdsBody;
    }
    return NdsBackground;
}

} // namespace

void DrawIcon(Loader::SMDH& smdh, const NdsIcon& icon) {
    constexpr u32 Size = 32;
    constexpr u32 TileSize = 8;
    constexpr u32 TilesPerRow = Size / TileSize;

    std::array<Color, Size * Size> colors;
    for (u32 y = 0; y < Size; y++) {
        for (u32 x = 0; x < Size; x++) {
            const u32 tile = y / TileSize * TilesPerRow + x / TileSize;
            const u32 pixel = tile * TileSize * TileSize + y % TileSize * TileSize + x % TileSize;
            const u32 index = icon.pixels[pixel / 2] >> (pixel % 2 * 4) & 0xF;
            const u16 color = icon.palette[index];
            const auto component = [color](u32 shift) {
                return static_cast<float>(color >> shift & 0x1F) / 31.0f;
            };
            // The menu of the DS shows the icons on white.
            colors[y * Size + x] =
                index == 0 ? White : Color{component(0), component(5), component(10)};
        }
    }
    DrawIcons(smdh, [&colors](float x, float y) {
        return colors[static_cast<u32>(y * Size) * Size + static_cast<u32>(x * Size)];
    });
}

void DrawIcon(Loader::SMDH& smdh, Handheld::Console console) {
    DrawIcons(smdh, [console](float x, float y) {
        return console == Handheld::Console::GBA ? DrawGba({x, y}) : DrawNds({x, y});
    });
}

} // namespace Core
