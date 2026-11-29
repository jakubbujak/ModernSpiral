#include "SpiralAnalyzer.h"

#include <cmath>

namespace
{
    // Original: N = nice_size(sr * 7500 / 44100) -> 8000 @ 44.1 kHz (about 0.18 s).
    // Here: the next power of two, so the FFT stays fast and the window length is about the same.
    int chooseFftOrder (double sr)
    {
        const double target = sr * 7500.0 / 44100.0;
        int order = 10;                                    // >= 1024
        while ((1 << order) < target && order < 15)        // <= 32768
            ++order;
        return order;
    }

    constexpr float silenceThreshold = 1.0e-7f;
}

bool SpiralAnalyzer::configure (double sr)
{
    if (sr <= 0.0)
        sr = 44100.0;

    if (juce::exactlyEqual (sr, sampleRate) && fft != nullptr)   // exact match intended: cache key
        return false;

    sampleRate = sr;
    const int order = chooseFftOrder (sr);
    const bool sizeChanged = (1 << order) != fftSize;
    fftSize = 1 << order;
    fft = std::make_unique<juce::dsp::FFT> (order);

    const auto n = static_cast<size_t> (fftSize);
    window.resize (n);
    inL.assign (n, 0.0f);
    inR.assign (n, 0.0f);
    fftIn.assign (n, {});
    fftOut.assign (n, {});
    magL.assign (n / 2, 0.0f);
    magR.assign (n / 2, 0.0f);
    binWeight.resize (n / 2);
    hue.resize (n);
    colours.assign (n, {});

    // Blackman window (FUN_10002fa0), with the original 1/sqrt(N) FFT normalisation folded in.
    // The extra 0.5 undoes the factor of 2 from unpacking two real spectra from one complex FFT.
    const double norm = 0.5 / std::sqrt ((double) fftSize);
    for (size_t i = 0; i < n; ++i)
    {
        const double x = juce::MathConstants<double>::twoPi * (double) i / (double) fftSize;
        window[i] = (float) ((0.42 - 0.5 * std::cos (x) + 0.08 * std::cos (2.0 * x)) * norm);
    }

    // Amplitude weighting: 0.05 * 0.5 * f^log10(4)  (about +3.6 dB/octave tilt).
    const double tilt = std::log10 (4.0);
    for (size_t k = 0; k < n / 2; ++k)
    {
        const double f = std::max (1.0, (double) k * sr / (double) fftSize);
        binWeight[k] = (float) (0.025 * std::pow (f, tilt));
    }

    // Hue per half-bin: 2.5 * 2^((ln f - ln 20) / (ln 22000 - ln 20)), L = 1/3, S = 1.
    const double l20 = std::log (20.0), lspan = std::log (22000.0) - l20;
    for (size_t i = 0; i < n; ++i)
    {
        const double f = std::max (1.0, (double) i * 0.5 * sr / (double) fftSize);
        const double h = 2.5 * std::pow (2.0, (std::log (f) - l20) / lspan);
        hue[i] = colour::hueToRgb (h, 1.0, 1.0 / 3.0);
    }

    lastWritePos = 0;
    idleFrames = 0;
    dark = true;
    lastGain = -1.0f;
    lastMode = -1;
    return sizeChanged;
}

bool SpiralAnalyzer::update (const AnalysisTap& tap, const Settings& s)
{
    if (fft == nullptr)
        return false;

    const bool settingsChanged = ! juce::exactlyEqual (s.gain, lastGain) || s.colourMode != lastMode;

    if (s.freeze)
    {
        if (settingsChanged)
            rebuildColours (s);   // gain / colour-mode changes still apply to the frozen picture
        return settingsChanged;
    }

    const auto writePos = tap.getWritePosition();
    const bool haveNewAudio = writePos != lastWritePos;
    lastWritePos = writePos;
    idleFrames = haveNewAudio ? 0 : idleFrames + 1;

    const size_t half = (size_t) fftSize / 2;
    const float decay = juce::jlimit (0.0f, 0.99f, s.decay);

    // Original: after 16 frames without audio the picture is cleared (here: faded by `decay`).
    if (idleFrames > 16)
    {
        if (dark)
        {
            if (settingsChanged)
                rebuildColours (s);
            return settingsChanged;
        }

        float peak = 0.0f;
        for (size_t k = 0; k < half; ++k)
        {
            magL[k] *= decay;
            magR[k] *= decay;
            peak = std::max (peak, magL[k] + magR[k]);
        }
        if (! (peak > silenceThreshold))
        {
            std::fill (magL.begin(), magL.end(), 0.0f);
            std::fill (magR.begin(), magR.end(), 0.0f);
            dark = true;
        }
        rebuildColours (s);
        return true;
    }

    tap.readLatest (inL.data(), inR.data(), fftSize);

    // Cheap silence check before the FFT (a stopped transport often still processes zeros).
    if (dark && ! settingsChanged && decay <= 0.0f)
    {
        const auto rl = juce::FloatVectorOperations::findMinAndMax (inL.data(), fftSize);
        const auto rr = juce::FloatVectorOperations::findMinAndMax (inR.data(), fftSize);
        const float amp = juce::jmax (std::abs (rl.getStart()), std::abs (rl.getEnd()),
                                      std::abs (rr.getStart()), std::abs (rr.getEnd()));
        if (amp < 1.0e-9f)
            return false;
    }

    // Both channels in one complex FFT: z = L + iR, then split the spectra.
    for (size_t i = 0; i < (size_t) fftSize; ++i)
        fftIn[i] = { inL[i] * window[i], inR[i] * window[i] };

    fft->perform (fftIn.data(), fftOut.data(), false);

    const size_t mask = (size_t) fftSize - 1;
    float peak = 0.0f;
    for (size_t k = 0; k < half; ++k)
    {
        const auto z  = fftOut[k];
        const auto zc = std::conj (fftOut[((size_t) fftSize - k) & mask]);
        float l = std::abs (z + zc);   // 2|X_L|, the 0.5 is in the window
        float r = std::abs (z - zc);   // 2|X_R|

        if (decay > 0.0f)
        {
            l = std::max (l, magL[k] * decay);
            r = std::max (r, magR[k] * decay);
        }
        magL[k] = l;
        magR[k] = r;
        peak = std::max (peak, l + r);
    }

    // Silence (for example a stopped transport that still processes): don't redraw a black
    // picture 60 times per second.
    if (! (peak > silenceThreshold) && ! std::isnan (peak))
    {
        if (dark && ! settingsChanged)
            return false;
        dark = true;
    }
    else
    {
        dark = false;
    }

    rebuildColours (s);
    return true;
}

void SpiralAnalyzer::rebuildColours (const Settings& s)
{
    lastGain = s.gain;
    lastMode = s.colourMode;

    const size_t half = (size_t) fftSize / 2;
    const double gain = std::max (0.0f, s.gain);

    if (s.colourMode == 0)
    {
        double prev = 0.0;
        for (size_t k = 0; k < half; ++k)
        {
            const double a = (double) (magL[k] + magR[k]) * binWeight[k];
            colours[2 * k] = colour::shade (gain * a, hue[2 * k]);
            if (k > 0)
                colours[2 * k - 1] = colour::shade ((prev + a) * 0.5 * gain, hue[2 * k - 1]);
            prev = a;
        }
    }
    else
    {
        const auto& lut = colour::stereoLut();
        auto lutIndex = [] (double l, double r)
        {
            const double sum = l + r;
            if (! (sum > 1.0e-12) || ! std::isfinite (sum))   // silence, NaN or inf
                return 32768;
            return juce::jlimit (0, 65536, (int) (r * 2.0 / sum * 32768.0 + 0.5));
        };

        double prev = 0.0;
        for (size_t k = 0; k < half; ++k)
        {
            const double a = (double) (magL[k] + magR[k]) * binWeight[k];
            colours[2 * k] = colour::shadeStereo (gain * a, lut[(size_t) lutIndex (magL[k], magR[k])]);
            if (k > 0)
            {
                const double l = 0.5 * (magL[k - 1] + magL[k]), r = 0.5 * (magR[k - 1] + magR[k]);
                colours[2 * k - 1] = colour::shadeStereo ((prev + a) * 0.5 * gain, lut[(size_t) lutIndex (l, r)]);
            }
            prev = a;
        }
    }

    colours[(size_t) fftSize - 1] = {};
}
