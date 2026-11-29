#pragma once

#include <array>
#include <cstdint>
#include <vector>

// Colour model recovered from SpiralCM.dll. All intermediate colours are 12-bit LINEAR
// (0..4095 per channel), as in the original framebuffer. See docs/REVERSE_ENGINEERING.md.
namespace ms::colour
{
struct RGB12 { uint16_t r = 0, g = 0, b = 0, a = 0; };   // RGBA16 texel layout
struct RGBf  { float r = 0, g = 0, b = 0; };

inline constexpr float lumaR = 0.125f, lumaG = 0.68f, lumaB = 0.195f;   // original weights

// FUN_1000abb0: equal-luminance hue wheel, period 3 (0 = R, 1 = G, 2 = B).
RGBf hueToRgb (double hue, double saturation, double lightness) noexcept;

// FUN_1000af10: highlight spill (desaturate towards white keeping luma).
void spill (uint32_t& r, uint32_t& g, uint32_t& b) noexcept;

// FUN_1000b000: intensity = min(12285, 2047.5 * amp^1.5) times the hue colour.
RGB12 shade (double amplitude, const RGBf& base) noexcept;

// Stereo position mode (FUN_1000b0b0 + Bézier LUT, index = 2R/(L+R) * 32768).
const std::vector<RGB12>& stereoLut();
RGB12 shadeStereo (double amplitude, const RGB12& lut) noexcept;

// Original display transfer (FUN_1000e440): exact sRGB OETF.
double srgbEncode (double linear) noexcept;
} // namespace ms::colour
