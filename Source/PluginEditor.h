#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include <juce_opengl/juce_opengl.h>
#include "PluginProcessor.h"
#include "SpiralGL.h"
#include "SpiralGeometry.h"

class SpiralLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    SpiralLookAndFeel();

    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider&) override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float pos, float minPos,
                           float maxPos, juce::Slider::SliderStyle, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&,
                               bool highlighted, bool down) override;
    void drawComboBox (juce::Graphics&, int w, int h, bool down, int, int, int, int, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;
    juce::Font getLabelFont (juce::Label&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;

    float uiScale = 1.0f;

    static const juce::Colour panelTop, panelBottom, ink, dimInk, accent, card;
};

// Small gear button that shows/hides the extra (modern) settings.
class CogButton final : public juce::Button
{
public:
    CogButton() : juce::Button ("Settings") { setClickingTogglesState (true); }
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;
};

// Extra settings card (not in the original): persistence, colours, bands, tuning, freeze.
class SettingsPanel final : public juce::Component
{
public:
    explicit SettingsPanel (juce::AudioProcessorValueTreeState&);
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    juce::Slider decaySlider, tuningSlider;
    juce::Label decayLabel, tuningLabel;
    juce::ComboBox colourModeBox, bandStyleBox;
    juce::TextButton freezeButton { "Freeze" };

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAttachment  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    std::unique_ptr<SliderAttachment> decayAtt, tuningAtt;
    std::unique_ptr<ComboAttachment> colourAtt, bandAtt;
    std::unique_ptr<ButtonAttachment> freezeAtt;
};

class SpiralAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                         private juce::Timer
{
public:
    explicit SpiralAudioProcessorEditor (SpiralAudioProcessor&);
    ~SpiralAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

private:
    void timerCallback() override;
    void setReadout (const spiral::PitchInfo&);
    float settingsFingerprint() const noexcept;

    static constexpr int baseWidth = 580, baseHeight = 600;

    SpiralAudioProcessor& spiralProcessor;
    SpiralLookAndFeel lnf;

    juce::OpenGLContext glContext;
    SpiralGL spiralGL { spiralProcessor, glContext };

    juce::Slider gainKnob;
    CogButton cogButton;
    SettingsPanel settingsPanel;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> gainAtt;

    std::atomic<float>* tuningParam = nullptr;
    std::array<std::atomic<float>*, 6> watchedParams {};

    juce::String readout;
    juce::Rectangle<float> spiralSquare, knobCard, readoutArea;
    uint64_t lastWritePos = 0;
    float lastFingerprint = -1.0f;
    int idleTicks = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SpiralAudioProcessorEditor)
};
