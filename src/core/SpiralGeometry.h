#pragma once

#include <cmath>

// Spiral mapping recovered from SpiralCM.dll (FUN_1000b9f0). The fragment shader in
// ui/SpiralShader.h implements the same formula; this CPU copy drives the pitch readout.
// Normalised square coordinates: (0,0) top-left .. (1,1) bottom-right.
// One octave per turn, turn spacing 0.046875 of the side, C at 12 o'clock, clockwise.
namespace ms::spiral
{
inline constexpr double turnSpacing = 0.046875;
inline constexpr double twoPi = 6.283185307179586;

inline double c0For (double a4) noexcept { return a4 * std::pow (2.0, -57.0 / 12.0); }

inline double octaveAt (double nx, double ny, double* band = nullptr) noexcept
{
    const double dx = nx - 0.5, dy = ny - 0.5;
    double theta = std::atan2 (dy, dx) + twoPi * 0.25;
    if (theta < 0.0)
        theta += twoPi;
    const double t = std::sqrt (dx * dx + dy * dy) / turnSpacing + 1.0 - theta / twoPi;
    const double n = std::floor (t);
    if (band) *band = t - n;
    return n + theta / twoPi;
}

struct PitchInfo
{
    bool valid = false;
    double frequency = 0.0;
    int noteIndex = 0, octave = 0, cents = 0;
};

inline PitchInfo pitchFromFrequency (double f, double a4) noexcept
{
    PitchInfo info;
    if (! (f >= 16.0 && f < 22050.0))
        return info;
    const double octave = std::log2 (f / c0For (a4));
    int oct = (int) std::floor (octave);
    const double semis = (octave - oct) * 12.0;
    int note = (int) std::lround (semis);
    const int cents = (int) std::lround ((semis - note) * 100.0);
    if (note == 12) { note = 0; ++oct; }
    info.valid = true; info.frequency = f; info.noteIndex = note; info.octave = oct; info.cents = cents;
    return info;
}

inline PitchInfo pitchAt (double nx, double ny, double a4) noexcept
{
    return pitchFromFrequency (c0For (a4) * std::pow (2.0, octaveAt (nx, ny)), a4);
}

inline const char* noteName (int i) noexcept
{
    static const char* const names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return names[(i % 12 + 12) % 12];
}
} // namespace ms::spiral
