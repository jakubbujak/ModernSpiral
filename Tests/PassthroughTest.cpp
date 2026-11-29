// Bit-exact pass-through test.
//
// Runs the real SpiralAudioProcessor (with the analysis tap active, as when the editor is open)
// on float and double buffers containing random values, full-scale values, denormals, signed
// zeros, infinities and NaN payloads. Then it requires output == input byte for byte.
// It also runs the analyser on the tapped audio (must not crash) and checks the spiral mapping.

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>
#include <cstdio>
#include <cstring>
#include <limits>
#include <random>
#include <cmath>

#include "PluginProcessor.h"
#include "SpiralAnalyzer.h"
#include "SpiralGeometry.h"

namespace
{
    template <typename T>
    void fillNasty (juce::AudioBuffer<T>& b, std::mt19937& rng)
    {
        std::uniform_real_distribution<T> dist ((T) -1.5, (T) 1.5);
        std::uniform_int_distribution<int> pick (0, 15);
        const T specials[] = { (T) 0, (T) -0.0, (T) 1, (T) -1,
                               std::numeric_limits<T>::denorm_min(), -std::numeric_limits<T>::denorm_min(),
                               std::numeric_limits<T>::min() / (T) 3, std::numeric_limits<T>::infinity(),
                               -std::numeric_limits<T>::infinity(), std::numeric_limits<T>::quiet_NaN(),
                               std::numeric_limits<T>::max(), std::numeric_limits<T>::lowest() };

        for (int c = 0; c < b.getNumChannels(); ++c)
            for (int i = 0; i < b.getNumSamples(); ++i)
            {
                const int p = pick (rng);
                b.setSample (c, i, p < 12 ? specials[p] : dist (rng));
            }
    }

    template <typename T>
    bool runOnce (SpiralAudioProcessor& proc, int channels, int blockSize, std::mt19937& rng)
    {
        juce::AudioBuffer<T> buffer (channels, blockSize), reference (channels, blockSize);
        juce::MidiBuffer midi;
        fillNasty (buffer, rng);
        reference.makeCopyOf (buffer);

        proc.processBlock (buffer, midi);

        for (int c = 0; c < channels; ++c)
            if (std::memcmp (buffer.getReadPointer (c), reference.getReadPointer (c), sizeof (T) * (size_t) blockSize) != 0)
                return false;
        return true;
    }
}

int main()
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    std::mt19937 rng (0x5b1a1u);

    SpiralAudioProcessor proc;
    proc.setEditorOpen (true);   // exercise the tap path

    int failures = 0, runs = 0;
    const double rates[] = { 44100.0, 48000.0, 96000.0, 192000.0 };
    const int blocks[] = { 1, 7, 32, 64, 128, 256, 441, 512, 1024, 2048, 4096 };

    for (const auto sr : rates)
    {
        for (const int chans : { 1, 2 })
        {
            const auto set = chans == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo();
            juce::AudioProcessor::BusesLayout layout;
            layout.inputBuses.add (set);
            layout.outputBuses.add (set);
            if (! proc.setBusesLayout (layout))
            {
                std::printf ("FAIL: layout with %d channel(s) rejected\n", chans);
                ++failures;
                continue;
            }

            for (const bool dbl : { false, true })
            {
                proc.setProcessingPrecision (dbl ? juce::AudioProcessor::doublePrecision
                                                 : juce::AudioProcessor::singlePrecision);
                proc.prepareToPlay (sr, 4096);

                for (const int bs : blocks)
                    for (int rep = 0; rep < 20; ++rep, ++runs)
                    {
                        const bool ok = dbl ? runOnce<double> (proc, chans, bs, rng)
                                            : runOnce<float>  (proc, chans, bs, rng);
                        if (! ok)
                        {
                            ++failures;
                            std::printf ("FAIL: sr=%.0f ch=%d %s block=%d\n", sr, chans, dbl ? "double" : "float", bs);
                        }
                    }

                proc.releaseResources();
            }

            // Analysis side on whatever ended up in the tap (includes NaN/inf): must not crash.
            SpiralAnalyzer analyzer;
            analyzer.configure (sr);
            for (int mode = 0; mode < 2; ++mode)
            {
                SpiralAnalyzer::Settings s;
                s.colourMode = mode;
                s.gain = 40.0f;
                s.decay = mode == 0 ? 0.0f : 0.5f;
                analyzer.update (proc.getTap(), s);
                if (analyzer.getColours().size() != (size_t) analyzer.getFftSize())
                {
                    std::printf ("FAIL: colour table size\n");
                    ++failures;
                }
            }
        }
    }

    // Spiral mapping: C at 12 o'clock on every turn, A4 = 440 Hz reachable, 1 octave per turn.
    {
        const double step = spiral::turnSpacing;
        for (int turn = 1; turn < 9; ++turn)
        {
            // Point straight above the centre on turn `turn`, in the middle of its band.
            const double ny = 0.5 - step * ((double) turn - 0.5);
            const auto info = spiral::pitchAt (0.5, ny, 440.0);
            if (! info.valid || info.noteIndex != 0 || info.cents != 0 || info.octave != turn)
            {
                std::printf ("FAIL: turn %d top is not C%d (note %d oct %d ct %d)\n",
                             turn, turn, info.noteIndex, info.octave, info.cents);
                ++failures;
            }
        }
        // A is 9/12 of a turn clockwise from C: at 270 degrees, i.e. the left side.
        const double nxA = 0.5 - step * (4.0 + 0.75 - 0.5);   // turn 5 (octave 4), band middle
        const auto a4 = spiral::pitchAt (nxA, 0.5, 440.0);
        if (! a4.valid || a4.noteIndex != 9 || a4.octave != 4 || std::abs (a4.frequency - 440.0) > 0.5)
        {
            std::printf ("FAIL: A4 mapping (note %d oct %d f %.2f)\n", a4.noteIndex, a4.octave, a4.frequency);
            ++failures;
        }
    }

    // Layouts that would break pass-through must be rejected.
    {
        juce::AudioProcessor::BusesLayout bad;
        bad.inputBuses.add (juce::AudioChannelSet::mono());
        bad.outputBuses.add (juce::AudioChannelSet::stereo());
        if (proc.checkBusesLayoutSupported (bad))
        {
            std::printf ("FAIL: mismatched in/out layout accepted\n");
            ++failures;
        }
    }

    std::printf ("%d runs, %d failures -> %s\n", runs, failures, failures == 0 ? "PASS (bit-exact)" : "FAIL");
    return failures == 0 ? 0 : 1;
}
