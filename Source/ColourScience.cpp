#include "ColourScience.h"

#include <algorithm>
#include <cmath>

namespace colour
{
namespace
{
    constexpr double pi = 3.14159265358979323846;

    // CIE L* -> relative luminance, as used by FUN_1000abb0.
    double lstarInverse (double l) noexcept
    {
        const double f = (l + 0.16) / 1.16;
        return f <= 0.20689655172413793 ? (f - 0.13793103448275862) * 0.12841854934601665
                                         : f * f * f;
    }

    double channelCurve (double hue, double offset) noexcept
    {
        double x = hue - offset;
        while (x < -1.0) x += 3.0;
        while (x >  2.0) x -= 3.0;
        x = std::clamp (x, -1.0, 1.0);
        const double a = std::abs (x);
        return a > 0.5 ? lstarInverse ((1.0 - a) * 2.0) : 1.0;
    }
}

RGBf hueToRgb (double hue, double saturation, double lightness) noexcept
{
    const double vr = channelCurve (hue, 0.0);
    const double vg = channelCurve (hue, 1.0);
    const double vb = channelCurve (hue, 2.0);

    double h = hue;
    while (h < 0.0) h += 1.0;
    while (h > 1.0) h -= 1.0;

    const double k     = 1.5 + 0.5 * std::cos (2.0 * pi * std::abs (h - 0.5));
    const double scale = k * lightness / (vr * lumaR + vg * lumaG + vb * lumaB);
    const double grey  = (1.0 - saturation) * lightness;

    return { float (scale * vr * saturation + grey),
             float (scale * vg * saturation + grey),
             float (scale * vb * saturation + grey) };
}

void spill (uint32_t& r, uint32_t& g, uint32_t& b) noexcept
{
    const uint32_t mx = std::max ({ r, g, b });
    if (mx <= 4095)
        return;

    // Y * 8 in Q12 (weights 4096 / 22282 / 6390 sum to 32768).
    const uint32_t y = (g * 0x570Au + b * 0x18F6u + r * 0x1000u) >> 12;

    if (y < 0x8000u)
    {
        const uint32_t s    = ((0x8000u - y) * 0x8000u) / (mx * 8u - y);
        const uint32_t grey = ((0x8000u - s) * y) >> 18;
        r = ((s * r) >> 15) + grey;
        g = ((s * g) >> 15) + grey;
        b = ((s * b) >> 15) + grey;
    }
    else
    {
        r = g = b = 0xFFF;
    }
}

RGB12 shade (double amplitude, const RGBf& base) noexcept
{
    if (! (amplitude > 0.0))   // also rejects NaN
        return {};

    const double iv = amplitude * std::sqrt (amplitude) * 2047.5;   // amplitude^1.5
    const int intensity = iv >= 12285.0 ? 12285 : static_cast<int> (iv);

    const auto fi = static_cast<float> (intensity);
    auto r = static_cast<uint32_t> (fi * base.r);
    auto g = static_cast<uint32_t> (fi * base.g);
    auto b = static_cast<uint32_t> (fi * base.b);
    spill (r, g, b);

    return { uint16_t (std::min (r, 4095u)), uint16_t (std::min (g, 4095u)), uint16_t (std::min (b, 4095u)), 0 };
}

const std::vector<RGB12>& stereoLut()
{
    // Smooth curve through (left, centre, right) per channel (original: cubic Béziers with
    // 1/3 tangents, i.e. a C1 spline through three points).
    static const std::vector<RGB12> lut = []
    {
        std::vector<RGB12> v (65537);
        const double pts[3][3] = { { 0.8, 0.0, 0.0 },     // R
                                   { 0.0, 0.147, 0.0 },   // G
                                   { 0.0, 0.0, 0.512 } }; // B

        auto eval = [] (const double* p, double x) // x in [0, 2]
        {
            // Catmull-Rom with clamped ends == the original's 1/3-tangent Béziers.
            const int seg  = x < 1.0 ? 0 : 1;
            const double t = x - seg;
            const double p0 = p[seg], p1 = p[seg + 1];
            const double m0 = seg == 0 ? (p[1] - p[0]) : (p[2] - p[0]) * 0.5;
            const double m1 = seg == 0 ? (p[2] - p[0]) * 0.5 : (p[2] - p[1]);
            const double t2 = t * t, t3 = t2 * t;
            return (2 * t3 - 3 * t2 + 1) * p0 + (t3 - 2 * t2 + t) * m0
                 + (-2 * t3 + 3 * t2) * p1 + (t3 - t2) * m1;
        };

        for (int i = 0; i <= 65536; ++i)
        {
            const double x = i / 32768.0;
            auto q = [&] (int c) { return uint16_t (std::clamp (eval (pts[c], x), 0.0, 1.0) * 4095.0 + 0.5); };
            v[(size_t) i] = { q (0), q (1), q (2), 0 };
        }
        return v;
    }();
    return lut;
}

RGB12 shadeStereo (double amplitude, const RGB12& lut) noexcept
{
    if (! (amplitude > 0.0))
        return {};

    const double iv = amplitude * std::sqrt (amplitude) * 2047.5;   // amplitude^1.5
    const uint32_t k = iv >= 1.0e6 ? 1000000u : static_cast<uint32_t> (iv);

    uint32_t r = (lut.r * k) >> 12, g = (lut.g * k) >> 12, b = (lut.b * k) >> 12;
    spill (r, g, b);
    return { uint16_t (std::min (r, 4095u)), uint16_t (std::min (g, 4095u)), uint16_t (std::min (b, 4095u)), 0 };
}

const std::array<uint8_t, 4096>& displayLut()
{
    static const std::array<uint8_t, 4096> lut = []
    {
        std::array<uint8_t, 4096> t {};
        for (int i = 0; i < 4096; ++i)
            t[(size_t) i] = uint8_t (std::lround (std::pow (i / 4095.0, 1.0 / 2.2) * 255.0));
        return t;
    }();
    return lut;
}
} // namespace colour
