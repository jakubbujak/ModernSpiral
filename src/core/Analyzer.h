#pragma once

#include <array>
#include <memory>
#include <vector>
#include "AnalysisTap.h"
#include "ColourScience.h"
#include "FFT.h"

namespace ms
{
// Spectrum analyser reproducing SpiralCM.dll's per-bin colouring. Runs on the render thread.
class Analyzer
{
public:
    struct Settings
    {
        float gain = 1.0f;     // 0..40
        int colourMode = 0;    // 0 frequency (original), 1 stereo
        float decay = 0.0f;    // 0 = original behaviour
        bool freeze = false;
        float a4 = 440.0f;     // for the chroma readout
    };

    // Returns true if the FFT size changed (texture must be reallocated).
    bool configure (double sampleRate);

    // Returns false when nothing changed (silence already dark, frozen, idle).
    bool update (const AnalysisTap& tap, const Settings& s);

    const std::vector<colour::RGB12>& colours() const noexcept { return cols; }   // size = fftSize
    int fftSize() const noexcept { return n; }
    double sampleRate() const noexcept { return sr; }

    // Pitch-class energy 0..1 (C..B), smoothed; drives the glowing note ring.
    const std::array<float, 12>& chroma() const noexcept { return chromaSmooth; }
    // Strongest pitch of the last frame (Hz), 0 if silent.
    double peakFrequency() const noexcept { return peakHz; }
    bool isDark() const noexcept { return dark; }

private:
    void rebuildColours (const Settings&);
    void computeChroma (const Settings&);

    double sr = 0.0;
    int n = 0;
    std::unique_ptr<FFT> fft;
    std::vector<float> window, inL, inR, magL, magR, binWeight;
    std::vector<FFT::cf> fftIn, fftOut;
    std::vector<colour::RGBf> hue;
    std::vector<colour::RGB12> cols;
    std::array<float, 12> chromaSmooth {};
    double peakHz = 0.0;

    uint64_t lastWritePos = 0;
    int idleFrames = 0;
    bool dark = true;
    float lastGain = -1.0f;
    int lastMode = -1;
};
} // namespace ms
