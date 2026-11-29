#include "Analyzer.h"

#include <algorithm>
#include <cmath>

namespace ms
{
namespace
{
    constexpr double twoPi = 6.283185307179586;
    constexpr float silence = 1.0e-7f;

    // Original: N = nice_size(sr * 7500 / 44100) = 8000 @ 44.1 kHz. Here: next power of two.
    int chooseOrder (double sr)
    {
        const double target = sr * 7500.0 / 44100.0;
        int order = 10;
        while ((1 << order) < target && order < 15)
            ++order;
        return order;
    }
}

bool Analyzer::configure (double newSr)
{
    if (newSr <= 0.0)
        newSr = 44100.0;
    if (newSr == sr && fft)
        return false;

    sr = newSr;
    const int order = chooseOrder (sr);
    const bool sizeChanged = (1 << order) != n;
    n = 1 << order;
    fft = std::make_unique<FFT> (order);

    const auto N = (size_t) n;
    window.resize (N);
    inL.assign (N, 0.0f);
    inR.assign (N, 0.0f);
    fftIn.assign (N, {});
    fftOut.assign (N, {});
    magL.assign (N / 2, 0.0f);
    magR.assign (N / 2, 0.0f);
    binWeight.resize (N / 2);
    hue.resize (N);
    cols.assign (N, {});

    // Blackman window (FUN_10002fa0) with the original 1/sqrt(N) normalisation; the extra 0.5
    // undoes the factor 2 of unpacking two real spectra from one complex FFT.
    const double norm = 0.5 / std::sqrt ((double) n);
    for (size_t i = 0; i < N; ++i)
    {
        const double x = twoPi * (double) i / (double) n;
        window[i] = (float) ((0.42 - 0.5 * std::cos (x) + 0.08 * std::cos (2.0 * x)) * norm);
    }

    // a_k = (|L|+|R|) * 0.05 * 0.5 * f^log10(4)
    const double tilt = std::log10 (4.0);
    for (size_t k = 0; k < N / 2; ++k)
        binWeight[k] = (float) (0.025 * std::pow (std::max (1.0, (double) k * sr / (double) n), tilt));

    // Hue per half-bin (FUN_1000b9f0 @ 0x1000c3c0): t = ln(f/20)/ln(1100), hue = 2.5 * t^2.
    // (x87 pow(ST1, ST0) with ST1 = t, ST0 = 2.0.) Red bass, green mids, blue highs.
    const double l20 = std::log (20.0), span = std::log (22000.0) - l20;
    for (size_t i = 0; i < N; ++i)
    {
        const double f = std::max (1.0, (double) i * 0.5 * sr / (double) n);
        const double t = (std::log (f) - l20) / span;
        hue[i] = colour::hueToRgb (2.5 * t * t, 1.0, 1.0 / 3.0);
    }

    lastWritePos = 0;
    idleFrames = 0;
    dark = true;
    lastGain = -1.0f;
    lastMode = -1;
    chromaSmooth.fill (0.0f);
    return sizeChanged;
}

bool Analyzer::update (const AnalysisTap& tap, const Settings& s)
{
    if (! fft)
        return false;

    const bool settingsChanged = s.gain != lastGain || s.colourMode != lastMode;
    if (s.freeze)
    {
        if (settingsChanged)
            rebuildColours (s);
        return settingsChanged;
    }

    const auto wp = tap.getWritePosition();
    idleFrames = wp != lastWritePos ? 0 : idleFrames + 1;
    lastWritePos = wp;

    const size_t half = (size_t) n / 2;
    const float decay = std::clamp (s.decay, 0.0f, 0.99f);

    // Original: 16 frames without audio clears the picture (here: fades with `decay`).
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
        if (! (peak > silence))
        {
            std::fill (magL.begin(), magL.end(), 0.0f);
            std::fill (magR.begin(), magR.end(), 0.0f);
            dark = true;
        }
        rebuildColours (s);
        computeChroma (s);
        return true;
    }

    tap.readLatest (inL.data(), inR.data(), n);

    if (dark && ! settingsChanged && decay <= 0.0f)
    {
        float amp = 0.0f;
        for (int i = 0; i < n; ++i)
            amp = std::max (amp, std::max (std::abs (inL[(size_t) i]), std::abs (inR[(size_t) i])));
        if (amp < 1.0e-9f)
            return false;   // silent input, picture already black
    }

    for (size_t i = 0; i < (size_t) n; ++i)
        fftIn[i] = { inL[i] * window[i], inR[i] * window[i] };
    fft->forward (fftIn.data(), fftOut.data());

    const size_t mask = (size_t) n - 1;
    float peak = 0.0f;
    for (size_t k = 0; k < half; ++k)
    {
        const auto z = fftOut[k];
        const auto zc = std::conj (fftOut[((size_t) n - k) & mask]);
        float l = std::abs (z + zc), r = std::abs (z - zc);
        if (decay > 0.0f)
        {
            l = std::max (l, magL[k] * decay);
            r = std::max (r, magR[k] * decay);
        }
        magL[k] = l;
        magR[k] = r;
        peak = std::max (peak, l + r);
    }

    if (! (peak > silence) && ! std::isnan (peak))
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
    computeChroma (s);
    return true;
}

void Analyzer::rebuildColours (const Settings& s)
{
    lastGain = s.gain;
    lastMode = s.colourMode;
    const size_t half = (size_t) n / 2;
    const double gain = std::max (0.0f, s.gain);

    if (s.colourMode == 0)
    {
        double prev = 0.0;
        for (size_t k = 0; k < half; ++k)
        {
            const double a = (double) (magL[k] + magR[k]) * binWeight[k];
            cols[2 * k] = colour::shade (gain * a, hue[2 * k]);
            if (k > 0)
                cols[2 * k - 1] = colour::shade ((prev + a) * 0.5 * gain, hue[2 * k - 1]);
            prev = a;
        }
    }
    else
    {
        const auto& lut = colour::stereoLut();
        auto index = [] (double l, double r)
        {
            const double sum = l + r;
            if (! (sum > 1.0e-12) || ! std::isfinite (sum))
                return 32768;
            return std::clamp ((int) (r * 2.0 / sum * 32768.0 + 0.5), 0, 65536);
        };
        double prev = 0.0;
        for (size_t k = 0; k < half; ++k)
        {
            const double a = (double) (magL[k] + magR[k]) * binWeight[k];
            cols[2 * k] = colour::shadeStereo (gain * a, lut[(size_t) index (magL[k], magR[k])]);
            if (k > 0)
                cols[2 * k - 1] = colour::shadeStereo ((prev + a) * 0.5 * gain,
                                                       lut[(size_t) index (0.5 * (magL[k - 1] + magL[k]), 0.5 * (magR[k - 1] + magR[k]))]);
            prev = a;
        }
    }
    cols[(size_t) n - 1] = {};
}

void Analyzer::computeChroma (const Settings& s)
{
    // Pitch-class energy between 40 Hz and 5 kHz, normalised to the strongest class.
    std::array<float, 12> e {};
    const double c0 = s.a4 * std::pow (2.0, -57.0 / 12.0);
    const double binHz = sr / (double) n;
    const size_t k0 = (size_t) std::max (1.0, 40.0 / binHz), k1 = std::min ((size_t) n / 2, (size_t) (5000.0 / binHz));
    float best = 0.0f;
    size_t bestK = 0;
    for (size_t k = k0; k < k1; ++k)
    {
        const float a = (magL[k] + magR[k]) * binWeight[k];
        const double semis = 12.0 * std::log2 ((double) k * binHz / c0);
        const int pc = ((int) std::lround (semis) % 12 + 12) % 12;
        e[(size_t) pc] += a * a;
        if (a > best) { best = a; bestK = k; }
    }
    float mx = 0.0f;
    for (auto v : e) mx = std::max (mx, v);
    for (size_t i = 0; i < 12; ++i)
    {
        const float target = (mx > 1.0e-12f && ! dark) ? std::sqrt (e[i] / mx) : 0.0f;
        chromaSmooth[i] += (target - chromaSmooth[i]) * (target > chromaSmooth[i] ? 0.5f : 0.12f);
    }
    peakHz = (best > 1.0e-4f && ! dark) ? (double) bestK * binHz : 0.0;
}
} // namespace ms
