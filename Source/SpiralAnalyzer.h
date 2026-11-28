#pragma once

#include <juce_dsp/juce_dsp.h>
#include "AnalysisTap.h"
#include "ColourScience.h"

// UI-thread spectrum analyser reproducing SpiralCM.dll's per-bin colouring.
// It never runs on the audio thread. It pulls the latest window from the AnalysisTap.
class SpiralAnalyzer
{
public:
    struct Settings
    {
        float gain       = 1.0f;   // "Colour Gain" 0..40
        int   colourMode = 0;      // 0 = frequency hue (original), 1 = stereo position
        float decay      = 0.0f;   // 0 = original behaviour (no smoothing)
        bool  freeze     = false;
    };

    // Picks the FFT size for `sampleRate` and rebuilds window, weights and hue tables.
    void configure (double sampleRate);

    // Computes a new frame. Returns false if nothing changed (frozen or idle and already dark).
    bool update (const AnalysisTap& tap, const Settings& settings);

    // One colour per half-bin (size = fftSize). Index i is the frequency i * sr / (2 * fftSize).
    const std::vector<colour::RGB12>& getColours() const noexcept { return colours; }

    int    getFftSize() const noexcept    { return fftSize; }
    double getSampleRate() const noexcept { return sampleRate; }

private:
    void rebuildColours (const Settings&);

    double sampleRate = 0.0;
    int fftSize = 0;
    std::unique_ptr<juce::dsp::FFT> fft;

    std::vector<float> window, inL, inR, work;
    std::vector<float> magL, magR;        // smoothed magnitudes, size fftSize/2
    std::vector<float> binWeight;         // 0.025 * f^log10(4)
    std::vector<colour::RGBf> hue;        // size fftSize (half-bins)
    std::vector<colour::RGB12> colours;   // size fftSize (half-bins)

    uint64_t lastWritePos = 0;
    int idleFrames = 0;
    bool dark = true;
};
