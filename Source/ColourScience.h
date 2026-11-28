#pragma once

#include <array>
#include <cstdint>
#include <vector>

// Colour model reconstructed from SpiralCM.dll. All intermediate colours are 12-bit LINEAR
// (0..4095 per channel), as in the original framebuffer. See docs/REVERSE_ENGINEERING.md.
namespace colour
{
    struct RGB12 { uint16_t r = 0, g = 0, b = 0, pad = 0; };   // 8 bytes, SIMD friendly
    struct RGBf  { float r = 0, g = 0, b = 0; };

    // Luminance weights used by the original for hue normalisation and highlight spill.
    inline constexpr float lumaR = 0.125f, lumaG = 0.68f, lumaB = 0.195f;

    // FUN_1000abb0: equal-luminance hue wheel. `hue` has period 3 (0 = R, 1 = G, 2 = B).
    RGBf hueToRgb (double hue, double saturation, double lightness) noexcept;

    // FUN_1000af10: if a channel exceeds 4095, desaturate towards white while keeping luma.
    void spill (uint32_t& r, uint32_t& g, uint32_t& b) noexcept;

    // FUN_1000b000 / FUN_1000b0b0 (mode 0): intensity^1.5 shaded colour.
    RGB12 shade (double amplitude, const RGBf& base) noexcept;

    // Stereo position LUT (original mode 1). Index = 2R/(L+R) * 32768, values 0..4095.
    const std::vector<RGB12>& stereoLut();
    RGB12 shadeStereo (double amplitude, const RGB12& lut) noexcept;

    // 12-bit linear -> 8-bit display (gamma 1/2.2, matching the original's 2.2 compositing).
    const std::array<uint8_t, 4096>& displayLut();
}
