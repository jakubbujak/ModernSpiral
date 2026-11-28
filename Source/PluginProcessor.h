#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "AnalysisTap.h"

namespace ParamIDs
{
    inline constexpr auto gain       = "gain";        // original "Colour Gain" (0..40 x)
    inline constexpr auto bandStyle  = "bandStyle";   // original LUT modes 0 / 1
    inline constexpr auto colourMode = "colourMode";  // frequency hue / stereo position
    inline constexpr auto decay      = "decay";       // new: visual persistence
    inline constexpr auto tuning     = "tuning";      // new: A4 reference (original: 440)
    inline constexpr auto freeze     = "freeze";      // new: hold the current picture
}

// Analyser-only processor.
//
// Contract: processBlock() NEVER writes to the audio buffer. Hosts that process in place get
// their samples back untouched. For hosts with separate in/out buffers, the JUCE wrappers copy
// input to output before processBlock (a memcpy, so bit-exact). Double precision is handled
// natively so 64-bit hosts never get a float round trip. Latency = 0, tail = 0.
class SpiralAudioProcessor final : public juce::AudioProcessor
{
public:
    SpiralAudioProcessor();
    ~SpiralAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}

    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;

    void processBlock (juce::AudioBuffer<float>&,  juce::MidiBuffer&) override;
    void processBlock (juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    bool supportsDoublePrecisionProcessing() const override { return true; }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Modern Spiral"; }
    bool acceptsMidi() const override  { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override                              { return 1; }
    int getCurrentProgram() override                           { return 0; }
    void setCurrentProgram (int) override                      {}
    const juce::String getProgramName (int) override           { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // ---- shared with the editor --------------------------------------------------------
    AnalysisTap& getTap() noexcept                         { return tap; }
    double getAnalysisSampleRate() const noexcept          { return currentSampleRate.load (std::memory_order_relaxed); }
    void setEditorOpen (bool open) noexcept                { editorOpen.store (open, std::memory_order_release); }
    juce::AudioProcessorValueTreeState& getState() noexcept { return state; }

    // Editor size persisted with the session (UI-thread only).
    juce::Point<int> savedEditorSize { 0, 0 };

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

private:
    template <typename SampleType>
    void tapBlock (const juce::AudioBuffer<SampleType>& buffer) noexcept;

    juce::AudioProcessorValueTreeState state;
    AnalysisTap tap;
    std::atomic<double> currentSampleRate { 44100.0 };
    std::atomic<bool> editorOpen { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SpiralAudioProcessor)
};
