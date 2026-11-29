#pragma once

#include <juce_dsp/juce_dsp.h>
#include "AnalysisTap.h"
#include "ColourScience.h"

// Spectrum analyser reproducing SpiralCM.dll's per-bin colouring.
// It runs on the OpenGL render thread, never on the audio thread or the message thread.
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
    // Returns true if the size changed.
    bool configure (double sampleRate);

    // Computes a new frame. Returns false when the colours did not change (silence that is
    // already dark, or frozen with the same settings), so the caller can skip work.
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

    std::vector<float> window, inL, inR;
    std::vector<juce::dsp::Complex<float>> fftIn, fftOut;
    std::vector<float> magL, magR;        // smoothed magnitudes, size fftSize/2
    std::vector<float> binWeight;         // 0.025 * f^log10(4)
    std::vector<colour::RGBf> hue;        // size fftSize (half-bins)
    std::vector<colour::RGB12> colours;   // size fftSize (half-bins)

    uint64_t lastWritePos = 0;
    int idleFrames = 0;
    bool dark = true;
    float lastGain = -1.0f;
    int lastMode = -1;
};
