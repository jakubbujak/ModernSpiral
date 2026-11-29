// Bit-exact pass-through + analysis sanity test (no framework).
// Runs SpiralCore::process with the analysis tap active on float and double buffers full of
// random values, denormals, signed zeros, infinities, NaN payloads and extremes, both in place
// and with separate buffers, and requires output == input byte for byte.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <random>
#include <vector>

#include "core/Analyzer.h"
#include "core/SpiralCore.h"
#include "core/SpiralGeometry.h"

namespace
{
template <typename T>
void fillNasty (std::vector<std::vector<T>>& ch, std::mt19937& rng)
{
    std::uniform_real_distribution<T> dist ((T) -1.5, (T) 1.5);
    std::uniform_int_distribution<int> pick (0, 15);
    const T specials[] = { (T) 0, (T) -0.0, (T) 1, (T) -1, std::numeric_limits<T>::denorm_min(),
                           -std::numeric_limits<T>::denorm_min(), std::numeric_limits<T>::min() / (T) 3,
                           std::numeric_limits<T>::infinity(), -std::numeric_limits<T>::infinity(),
                           std::numeric_limits<T>::quiet_NaN(), std::numeric_limits<T>::max(), std::numeric_limits<T>::lowest() };
    for (auto& c : ch)
        for (auto& v : c)
        {
            const int p = pick (rng);
            v = p < 12 ? specials[p] : dist (rng);
        }
    // A signalling-ish NaN payload that must survive untouched.
    if (! ch.empty() && ! ch[0].empty())
    {
        if constexpr (sizeof (T) == 4) { uint32_t bits = 0x7FA00001u; std::memcpy (&ch[0][0], &bits, 4); }
        else { uint64_t bits = 0x7FF4000000000001ull; std::memcpy (&ch[0][0], &bits, 8); }
    }
}

template <typename T>
bool runOnce (ms::SpiralCore& core, int channels, int n, bool inPlace, std::mt19937& rng)
{
    std::vector<std::vector<T>> in ((size_t) channels, std::vector<T> ((size_t) n)), out = in, ref;
    fillNasty (in, rng);
    ref = in;
    std::vector<const T*> ip;
    std::vector<T*> op;
    for (int c = 0; c < channels; ++c)
    {
        ip.push_back (in[(size_t) c].data());
        op.push_back (inPlace ? in[(size_t) c].data() : out[(size_t) c].data());
    }
    core.process (ip.data(), op.data(), channels, channels, n);
    for (int c = 0; c < channels; ++c)
    {
        const T* result = inPlace ? in[(size_t) c].data() : out[(size_t) c].data();
        if (std::memcmp (result, ref[(size_t) c].data(), sizeof (T) * (size_t) n) != 0) return false;
        if (! inPlace && std::memcmp (in[(size_t) c].data(), ref[(size_t) c].data(), sizeof (T) * (size_t) n) != 0) return false;
    }
    return true;
}
} // namespace

int main()
{
    std::mt19937 rng (0x5b1a1u);
    int failures = 0, runs = 0;
    ms::SpiralCore core { false };
    core.setEditorOpen (true);   // exercise the tap

    for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        core.setSampleRate (sr);
        for (int ch : { 1, 2, 6 })
            for (int n : { 1, 7, 32, 64, 128, 441, 512, 1024, 4096 })
                for (bool inPlace : { true, false })
                    for (int rep = 0; rep < 8; ++rep, runs += 2)
                    {
                        if (! runOnce<float> (core, ch, n, inPlace, rng))  { ++failures; std::printf ("FAIL float sr=%.0f ch=%d n=%d inPlace=%d\n", sr, ch, n, inPlace); }
                        if (! runOnce<double> (core, ch, n, inPlace, rng)) { ++failures; std::printf ("FAIL double sr=%.0f ch=%d n=%d inPlace=%d\n", sr, ch, n, inPlace); }
                    }

        // Analysis on whatever reached the tap (NaN/inf included) must not crash.
        ms::Analyzer an;
        an.configure (sr);
        for (int mode = 0; mode < 2; ++mode)
        {
            ms::Analyzer::Settings s;
            s.colourMode = mode;
            s.gain = 40.0f;
            s.decay = mode ? 0.5f : 0.0f;
            an.update (core.tap, s);
            if ((int) an.colours().size() != an.fftSize()) { ++failures; std::printf ("FAIL colour table size\n"); }
        }
    }

    // Colour sanity: a 110 Hz sine must light up mostly red (bass), 2 kHz mostly green.
    {
        ms::SpiralCore c2 { false };
        c2.setEditorOpen (true);
        c2.setSampleRate (48000.0);
        auto measure = [&] (double hz, int& rOut, int& gOut, int& bOut)
        {
            std::vector<float> buf (16384);
            for (size_t i = 0; i < buf.size(); ++i) buf[i] = 0.01f * (float) std::sin (2.0 * 3.141592653589793 * hz * (double) i / 48000.0);
            const float* p[2] = { buf.data(), buf.data() };
            float* o[2] = { buf.data(), buf.data() };
            c2.process (p, o, 2, 2, (int) buf.size());
            ms::Analyzer an;
            an.configure (48000.0);
            ms::Analyzer::Settings s;
            s.gain = 1.0f;
            an.update (c2.tap, s);
            const auto& cols = an.colours();
            const size_t idx = (size_t) std::lround (hz * 2.0 * an.fftSize() / 48000.0);
            rOut = cols[idx].r; gOut = cols[idx].g; bOut = cols[idx].b;
        };
        int r = 0, g = 0, b = 0;
        measure (110.0, r, g, b);
        if (! (r > g && r > b)) { ++failures; std::printf ("FAIL 110 Hz not red-dominant (%d %d %d)\n", r, g, b); }
        measure (2000.0, r, g, b);
        if (! (g > r && g > b)) { ++failures; std::printf ("FAIL 2 kHz not green-dominant (%d %d %d)\n", r, g, b); }
    }

    // Spiral mapping: C at 12 o'clock on every turn, A4 = 440 Hz on the left side.
    {
        const double step = ms::spiral::turnSpacing;
        for (int turn = 1; turn < 9; ++turn)
        {
            const auto info = ms::spiral::pitchAt (0.5, 0.5 - step * ((double) turn - 0.5), 440.0);
            if (! info.valid || info.noteIndex != 0 || info.cents != 0 || info.octave != turn)
            { ++failures; std::printf ("FAIL turn %d top (note %d oct %d ct %d)\n", turn, info.noteIndex, info.octave, info.cents); }
        }
        const auto a4 = ms::spiral::pitchAt (0.5 - step * 4.25, 0.5, 440.0);
        if (! a4.valid || a4.noteIndex != 9 || a4.octave != 4 || std::abs (a4.frequency - 440.0) > 0.5)
        { ++failures; std::printf ("FAIL A4 (note %d oct %d f %.2f)\n", a4.noteIndex, a4.octave, a4.frequency); }
    }

    // State round trip.
    {
        ms::SpiralCore a { false }, b { false };
        a.params.set (ms::kGain, 3.25);
        a.params.set (ms::kColourMode, 1);
        a.uiWidth = 900;
        const auto s = a.saveState();
        if (! b.loadState (s.data(), s.size()) || std::abs (b.params.get (ms::kGain) - 3.25f) > 1e-5f
            || b.params.get (ms::kColourMode) != 1.0f || b.uiWidth.load() != 900)
        { ++failures; std::printf ("FAIL state round trip\n"); }
    }

    std::printf ("%d runs, %d failures -> %s\n", runs, failures, failures == 0 ? "PASS (bit-exact)" : "FAIL");
    return failures == 0 ? 0 : 1;
}
