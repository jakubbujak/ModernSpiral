#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "SpiralAnalyzer.h"
#include "SpiralRenderer.h"

class SpiralLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    SpiralLookAndFeel();

    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&,
                               bool highlighted, bool down) override;
    void drawComboBox (juce::Graphics&, int w, int h, bool down, int, int, int, int, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;
    juce::Label* createSliderTextBox (juce::Slider&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;

    float uiScale = 1.0f;

    static const juce::Colour background, panel, accent, text, dimText;
};

// Draws the spiral image plus note labels; reports the pitch under the mouse.
class SpiralView final : public juce::Component
{
public:
    explicit SpiralView (SpiralRenderer& r) : renderer (r) {}

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

    std::function<void (const SpiralRenderer::PitchInfo&)> onHover;

private:
    SpiralRenderer& renderer;
};

class SpiralAudioProcessorEditor final : public juce::AudioProcessorEditor
{
public:
    explicit SpiralAudioProcessorEditor (SpiralAudioProcessor&);
    ~SpiralAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void onFrame (double timestampSec);
    void updateGeometryIfNeeded (double nowSec);
    void setReadout (const SpiralRenderer::PitchInfo&);
    SpiralAnalyzer::Settings readSettings() const;

    static constexpr int baseWidth = 600, baseHeight = 700;

    SpiralAudioProcessor& spiralProcessor;
    SpiralLookAndFeel lnf;

    SpiralAnalyzer analyzer;
    SpiralRenderer renderer;
    SpiralView spiralView { renderer };

    juce::Slider gainKnob, decayKnob, tuningSlider;
    juce::Label gainLabel, decayLabel, tuningLabel;
    juce::ComboBox colourModeBox, bandStyleBox;
    juce::TextButton freezeButton { "FREEZE" };

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAttachment  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    std::unique_ptr<SliderAttachment> gainAtt, decayAtt, tuningAtt;
    std::unique_ptr<ComboAttachment> colourAtt, bandAtt;
    std::unique_ptr<ButtonAttachment> freezeAtt;

    std::atomic<float>* gainParam = nullptr;
    std::atomic<float>* decayParam = nullptr;
    std::atomic<float>* tuningParam = nullptr;
    std::atomic<float>* colourParam = nullptr;
    std::atomic<float>* bandParam = nullptr;
    std::atomic<float>* freezeParam = nullptr;

    juce::String readout;
    juce::Rectangle<int> headerArea, footerArea;

    SpiralRenderer::Geometry pendingGeometry;
    double pendingSince = 0.0;
    double lastFrameTime = 0.0;
    double fpsEstimate = 0.0;

    std::unique_ptr<juce::VBlankAttachment> vblank;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SpiralAudioProcessorEditor)
};
