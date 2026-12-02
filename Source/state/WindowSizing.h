#pragma once

#include <algorithm>

namespace mm::window
{
/** Window size in logical pixels. */
struct Size
{
    int width = 0;
    int height = 0;

    friend constexpr bool operator== (const Size&, const Size&) = default;
};

inline constexpr Size minimumSize { 480, 300 };
inline constexpr Size maximumSize { 16384, 16384 };
inline constexpr Size size100 { 1280, 800 };  // reference size, 100 percent
inline constexpr Size size125 { 1600, 1000 }; // D-056: 125 percent
inline constexpr Size size150 { 1920, 1200 }; // D-056: 150 percent

/** D-056: the three sectors of the scale switch in the top bar (was 100 / 120 percent). */
enum class SizePreset
{
    percent100,
    percent125,
    percent150,
    custom
};

constexpr SizePreset presetFor (Size s) noexcept
{
    if (s == size100)
        return SizePreset::percent100;
    if (s == size125)
        return SizePreset::percent125;
    if (s == size150)
        return SizePreset::percent150;
    return SizePreset::custom;
}

constexpr Size sizeOf (SizePreset p) noexcept
{
    switch (p)
    {
        case SizePreset::percent125: return size125;
        case SizePreset::percent150: return size150;
        case SizePreset::percent100:
        case SizePreset::custom: break;
    }
    return size100;
}

/** Limits a stored size to the visible work area and the allowed range.
    A work area with a non-positive dimension is treated as unknown. */
constexpr Size clampToWorkArea (Size requested, Size workArea) noexcept
{
    int w = requested.width;
    int h = requested.height;

    if (workArea.width > 0)
        w = std::min (w, workArea.width);

    if (workArea.height > 0)
        h = std::min (h, workArea.height);

    w = std::clamp (w, minimumSize.width, maximumSize.width);
    h = std::clamp (h, minimumSize.height, maximumSize.height);
    return { w, h };
}

/** Uniform scale relative to the 100 percent reference size. */
constexpr float scaleFactor (Size s) noexcept
{
    return std::min (static_cast<float> (s.width) / static_cast<float> (size100.width),
                     static_cast<float> (s.height) / static_cast<float> (size100.height));
}

constexpr const char* presetName (SizePreset p) noexcept
{
    switch (p)
    {
        case SizePreset::percent100: return "100%";
        case SizePreset::percent125: return "125%";
        case SizePreset::percent150: return "150%";
        case SizePreset::custom: break;
    }

    return "custom";
}
} // namespace mm::window
