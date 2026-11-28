#include "PluginProcessor.h"
#include "PluginEditor.h"

SpiralAudioProcessor::SpiralAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      state (*this, nullptr, "ModernSpiral", createLayout())
{
}

juce::AudioProcessorValueTreeState::ParameterLayout SpiralAudioProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    // Original: "Colour Gain", 0..40, default 1, step 0.01, unit "x".
    NormalisableRange<float> gainRange (0.0f, 40.0f, 0.01f);
    gainRange.setSkewForCentre (2.0f);
    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { ParamIDs::gain, 1 }, "Colour Gain", gainRange, 1.0f,
        AudioParameterFloatAttributes().withLabel ("x")
            .withStringFromValueFunction ([] (float v, int) { return String (v, 2) + " x"; })));

    // The visual-only settings below are not automatable so they stay out of automation lanes.
    layout.add (std::make_unique<AudioParameterChoice> (
        ParameterID { ParamIDs::bandStyle, 1 }, "Band Style", StringArray { "Smooth", "Sharp" }, 0,
        AudioParameterChoiceAttributes().withAutomatable (false)));

    layout.add (std::make_unique<AudioParameterChoice> (
        ParameterID { ParamIDs::colourMode, 1 }, "Colour Mode", StringArray { "Frequency", "Stereo" }, 0,
        AudioParameterChoiceAttributes().withAutomatable (false)));

    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { ParamIDs::decay, 1 }, "Persistence", NormalisableRange<float> (0.0f, 0.98f, 0.01f), 0.0f,
        AudioParameterFloatAttributes().withAutomatable (false)
            .withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v * 100.0f)) + " %"; })));

    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { ParamIDs::tuning, 1 }, "A4 Tuning", NormalisableRange<float> (415.0f, 466.0f, 0.1f), 440.0f,
        AudioParameterFloatAttributes().withAutomatable (false).withLabel ("Hz")));

    layout.add (std::make_unique<AudioParameterBool> (
        ParameterID { ParamIDs::freeze, 1 }, "Freeze", false,
        AudioParameterBoolAttributes().withAutomatable (false)));

    return layout;
}

void SpiralAudioProcessor::prepareToPlay (double sampleRate, int)
{
    currentSampleRate.store (sampleRate > 0.0 ? sampleRate : 44100.0, std::memory_order_relaxed);
}

bool SpiralAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in  = layouts.getMainInputChannelSet();
    const auto out = layouts.getMainOutputChannelSet();

    // Pass-through requires identical, non-empty main buses. Any channel count is accepted
    // (mono, stereo, surround); only channels 0/1 drive the display.
    return ! in.isDisabled() && in == out;
}

template <typename SampleType>
void SpiralAudioProcessor::tapBlock (const juce::AudioBuffer<SampleType>& buffer) noexcept
{
    // Read-only access. Nothing in this function can modify the host's audio.
    if (! editorOpen.load (std::memory_order_acquire))
        return;

    const int n  = buffer.getNumSamples();
    const int ch = juce::jmin (buffer.getNumChannels(), getTotalNumInputChannels());

    if (n <= 0 || ch <= 0)
        return;

    const SampleType* l = buffer.getReadPointer (0);
    const SampleType* r = ch > 1 ? buffer.getReadPointer (1) : l;
    tap.push (l, r, n);
}

void SpiralAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    tapBlock (buffer);
}

void SpiralAudioProcessor::processBlock (juce::AudioBuffer<double>& buffer, juce::MidiBuffer&)
{
    tapBlock (buffer);
}

void SpiralAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto tree = state.copyState();
    tree.setProperty ("uiWidth",  savedEditorSize.x, nullptr);
    tree.setProperty ("uiHeight", savedEditorSize.y, nullptr);

    if (auto xml = tree.createXml())
        copyXmlToBinary (*xml, destData);
}

void SpiralAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
    {
        if (xml->hasTagName (state.state.getType()))
        {
            auto tree = juce::ValueTree::fromXml (*xml);
            savedEditorSize = { (int) tree.getProperty ("uiWidth", 0), (int) tree.getProperty ("uiHeight", 0) };
            state.replaceState (tree);
        }
    }
}

juce::AudioProcessorEditor* SpiralAudioProcessor::createEditor()
{
    return new SpiralAudioProcessorEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SpiralAudioProcessor();
}
