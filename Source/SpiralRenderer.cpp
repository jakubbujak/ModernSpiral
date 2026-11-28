#include "SpiralRenderer.h"

#include <cmath>

namespace
{
    constexpr double twoPi = 6.283185307179586;

    double c0For (double a4) noexcept { return a4 * std::pow (2.0, -57.0 / 12.0); }   // 440 -> 16.3516
}

double SpiralRenderer::octaveAt (double x, double y, double* bandPos) const noexcept
{
    const double size = (double) geometry.size;
    const double d    = size * 0.046875;              // pixels per turn (24 @ 512)
    const double c    = (size - 1.0) * 0.5;
    const double dx = x - c, dy = y - c;

    double theta = std::atan2 (dy, dx) + twoPi * 0.25;  // 0 at 12 o'clock, clockwise
    if (theta < 0.0)
        theta += twoPi;

    const double r = std::sqrt (dx * dx + dy * dy);
    const double t = (r + d - d * theta / twoPi) / d;
    const double n = std::floor (t);

    if (bandPos != nullptr)
        *bandPos = t - n;

    return n + theta / twoPi;
}

void SpiralRenderer::setGeometry (const Geometry& g)
{
    if (built && g == geometry)
        return;

    geometry = g;
    built = true;

    const int size = juce::jmax (16, g.size);
    geometry.size = size;
    lut.assign ((size_t) size * (size_t) size, Tap4 {});
    // CPU-side image: written every frame, so keep it out of GPU-backed image types.
    image = juce::Image (juce::Image::ARGB, size, size, true, juce::SoftwareImageType());

    const double c0     = c0For (g.a4);
    const double binHz  = 2.0 * (double) g.fftSize / g.sampleRate;    // half-bins per Hz
    const int    cutoff = juce::jmin (g.fftSize - 1,
                                      (int) ((double) g.fftSize * 44000.0 / g.sampleRate + 0.5));
    const double d      = size * 0.046875;
    const double edge   = juce::jmax (1.0, size / 512.0);              // sharp-mode AA width

    auto fillPair = [cutoff] (Tap4& tap, int slot, double bin, double weight)
    {
        if (! (bin >= 0.0))
            bin = 0.0;
        const double fl = std::floor (bin);
        const double fr = bin - fl;
        int i0 = (int) fl, i1 = i0 + 1;
        auto w0 = (uint16_t) ((1.0 - fr) * 32768.0 * weight + 0.5);
        auto w1 = (uint16_t) (fr * 32768.0 * weight + 0.5);
        if (i0 >= cutoff) { i0 = 0; w0 = 0; }
        if (i1 >= cutoff) { i1 = 0; w1 = 0; }
        tap.idx[slot] = (uint16_t) i0;  tap.w[slot] = w0;
        tap.idx[slot + 1] = (uint16_t) i1;  tap.w[slot + 1] = w1;
    };

    for (int y = 0; y < size; ++y)
    {
        for (int x = 0; x < size; ++x)
        {
            double u = 0.0;
            const double octave = octaveAt (x, y, &u);
            double a = std::abs (u - 0.5);

            if (g.bandStyle == 1)
            {
                const double inner = d * 0.5 - edge;
                a = juce::jmax (0.0, ((a * d - inner) * 0.5) / (d * 0.5 - inner));
            }
            else
            {
                a = (1.0 - std::cos (juce::MathConstants<double>::pi * a)) * 0.5;
            }

            const double f   = c0 * std::pow (2.0, octave);
            const double bin = f * binHz;

            auto& tap = lut[(size_t) y * (size_t) size + (size_t) x];
            fillPair (tap, 0, bin, 1.0 - a);
            fillPair (tap, 2, u >= 0.5 ? bin * 2.0 : bin * 0.5, a);
        }
    }
}

const juce::Image& SpiralRenderer::render (const std::vector<colour::RGB12>& colours)
{
    if (! built || colours.size() < (size_t) geometry.fftSize)
        return image;

    const auto& gamma = colour::displayLut();
    const int size = geometry.size;
    const colour::RGB12* col = colours.data();
    const Tap4* src = lut.data();

    juce::Image::BitmapData bmp (image, juce::Image::BitmapData::writeOnly);

    for (int y = 0; y < size; ++y)
    {
        auto* row = reinterpret_cast<uint32_t*> (bmp.getLinePointer (y));

        for (int x = 0; x < size; ++x, ++src)
        {
            uint32_t r = 0, g = 0, b = 0;
            for (int t = 0; t < 4; ++t)
            {
                const auto& c = col[src->idx[t]];
                const uint32_t w = src->w[t];
                r += c.r * w;
                g += c.g * w;
                b += c.b * w;
            }
            r = juce::jmin (4095u, r >> 15);
            g = juce::jmin (4095u, g >> 15);
            b = juce::jmin (4095u, b >> 15);

            // juce::PixelARGB native layout (premultiplied, alpha = 255).
            row[x] = 0xff000000u | ((uint32_t) gamma[r] << 16) | ((uint32_t) gamma[g] << 8) | gamma[b];
        }
    }

    return image;
}

SpiralRenderer::PitchInfo SpiralRenderer::pitchAt (double nx, double ny) const noexcept
{
    PitchInfo info;
    if (! built || nx < 0.0 || ny < 0.0 || nx > 1.0 || ny > 1.0)
        return info;

    const double size   = (double) geometry.size;
    const double octave = octaveAt (nx * (size - 1.0), ny * (size - 1.0), nullptr);
    const double f      = c0For (geometry.a4) * std::pow (2.0, octave);

    if (f >= 22050.0 || f < 16.0)
        return info;

    // Original readout: octave = floor, note = round(frac * 12), cents = remainder.
    int oct = (int) std::floor (octave);
    const double semis = (octave - oct) * 12.0;
    int note = (int) std::lround (semis);
    const int cents = (int) std::lround ((semis - note) * 100.0);
    if (note == 12) { note = 0; ++oct; }

    info.valid = true;
    info.frequency = f;
    info.noteIndex = note;
    info.octave = oct;
    info.cents = cents;
    return info;
}
