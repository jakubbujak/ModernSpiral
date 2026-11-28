#pragma once

#include <juce_graphics/juce_graphics.h>
#include "ColourScience.h"

// Reproduces the per-pixel spiral lookup table of SpiralCM.dll (FUN_1000b9f0) at any
// resolution: an Archimedean spiral with one octave per turn, C at 12 o'clock, clockwise.
// Each pixel blends 4 half-bin colours (its pitch and the same pitch class one octave away).
class SpiralRenderer
{
public:
    struct Geometry
    {
        int    size       = 512;     // square side in physical pixels
        int    fftSize    = 8192;
        double sampleRate = 44100.0;
        double a4         = 440.0;
        int    bandStyle  = 0;       // 0 = smooth, 1 = sharp

        bool operator== (const Geometry& o) const noexcept
        {
            // Exact comparison intended: this is a cache key, not a numeric tolerance test.
            return size == o.size && fftSize == o.fftSize && juce::exactlyEqual (sampleRate, o.sampleRate)
                && juce::exactlyEqual (a4, o.a4) && bandStyle == o.bandStyle;
        }
    };

    struct PitchInfo
    {
        bool   valid = false;
        double frequency = 0.0;
        int    noteIndex = 0;   // 0 = C .. 11 = B
        int    octave = 0;
        int    cents = 0;
    };

    // Rebuilds the LUT when the geometry changes (UI thread).
    void setGeometry (const Geometry& g);
    const Geometry& getGeometry() const noexcept { return geometry; }

    // Renders into the internal image and returns it (ARGB, size x size).
    const juce::Image& render (const std::vector<colour::RGB12>& colours);
    const juce::Image& getImage() const noexcept { return image; }

    // Pitch under a point in normalised square coordinates (0..1).
    PitchInfo pitchAt (double nx, double ny) const noexcept;

    static double turnsPerSide() noexcept { return 1.0 / 0.046875 / 2.0; }   // about 10.67 octaves to the edge

private:
    struct Tap4 { uint16_t idx[4]; uint16_t w[4]; };   // 16 bytes per pixel, Q15 weights

    double octaveAt (double x, double y, double* bandPos) const noexcept;

    Geometry geometry;
    bool built = false;
    std::vector<Tap4> lut;
    juce::Image image;
};
