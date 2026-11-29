#pragma once

#include <cmath>

// Spiral mapping recovered from SpiralCM.dll (FUN_1000b9f0). This is the CPU version, used
// for the mouse readout. The GPU fragment shader in SpiralGL.cpp uses the same formula.
//
// Coordinates are normalised to the spiral square: (0,0) top-left, (1,1) bottom-right.
// One octave per turn, turn spacing = 0.046875 of the square side (24 px at 512 px),
// C at 12 o'clock, pitch rising clockwise and outwards.
namespace spiral
{
    inline constexpr double turnSpacing = 0.046875;
    inline constexpr double twoPi = 6.283185307179586;

    inline double c0For (double a4) noexcept { return a4 * std::pow (2.0, -57.0 / 12.0); }   // 440 -> 16.3516

    // Returns log2(f / C0). `band` (optional) receives the position across the band, 0..1.
    inline double octaveAt (double nx, double ny, double* band = nullptr) noexcept
    {
        const double dx = nx - 0.5, dy = ny - 0.5;
        double theta = std::atan2 (dy, dx) + twoPi * 0.25;
        if (theta < 0.0)
            theta += twoPi;

        const double t = std::sqrt (dx * dx + dy * dy) / turnSpacing + 1.0 - theta / twoPi;
        const double n = std::floor (t);
        if (band != nullptr)
            *band = t - n;
        return n + theta / twoPi;
    }

    struct PitchInfo
    {
        bool   valid = false;
        double frequency = 0.0;
        int    noteIndex = 0;   // 0 = C .. 11 = B
        int    octave = 0;
        int    cents = 0;
    };

    // Same rounding as the original readout (FUN_10011570).
    inline PitchInfo pitchAt (double nx, double ny, double a4) noexcept
    {
        PitchInfo info;
        const double octave = octaveAt (nx, ny);
        const double f = c0For (a4) * std::pow (2.0, octave);
        if (! (f >= 16.0 && f < 22050.0))
            return info;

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
}
