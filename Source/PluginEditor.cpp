#include "PluginEditor.h"

namespace
{
    const char* const noteNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

    juce::Font uiFont (float height, bool bold = false)
    {
        return juce::Font (juce::FontOptions (height, bold ? juce::Font::bold : juce::Font::plain));
    }
}

// =====================================================================================
// Look and feel
// =====================================================================================
const juce::Colour SpiralLookAndFeel::background { 0xff0a0c10 };
const juce::Colour SpiralLookAndFeel::panel      { 0xff151a22 };
const juce::Colour SpiralLookAndFeel::accent     { 0xff4fd1c5 };
const juce::Colour SpiralLookAndFeel::text       { 0xffe6ebf2 };
const juce::Colour SpiralLookAndFeel::dimText    { 0xff7d8796 };

SpiralLookAndFeel::SpiralLookAndFeel()
{
    setColour (juce::ResizableWindow::backgroundColourId, background);
    setColour (juce::Slider::textBoxTextColourId, text);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::trackColourId, accent);
    setColour (juce::Slider::backgroundColourId, panel.brighter (0.15f));
    setColour (juce::Slider::thumbColourId, text);
    setColour (juce::Label::textColourId, dimText);
    setColour (juce::ComboBox::textColourId, text);
    setColour (juce::ComboBox::backgroundColourId, panel);
    setColour (juce::ComboBox::outlineColourId, juce::Colours::transparentBlack);
    setColour (juce::ComboBox::arrowColourId, dimText);
    setColour (juce::PopupMenu::backgroundColourId, panel);
    setColour (juce::PopupMenu::textColourId, text);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, accent.withAlpha (0.25f));
    setColour (juce::PopupMenu::highlightedTextColourId, text);
    setColour (juce::TextButton::textColourOffId, dimText);
    setColour (juce::TextButton::textColourOnId, background);
}

void SpiralLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                                          float startAngle, float endAngle, juce::Slider& s)
{
    const auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (3.0f * uiScale);
    const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto centre = bounds.getCentre();
    const float thick = juce::jmax (2.0f, radius * 0.14f);
    const float angle = startAngle + pos * (endAngle - startAngle);

    juce::Path track;
    track.addCentredArc (centre.x, centre.y, radius - thick * 0.5f, radius - thick * 0.5f, 0.0f,
                         startAngle, endAngle, true);
    g.setColour (panel.brighter (0.25f));
    g.strokePath (track, juce::PathStrokeType (thick, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    juce::Path value;
    value.addCentredArc (centre.x, centre.y, radius - thick * 0.5f, radius - thick * 0.5f, 0.0f,
                         startAngle, angle, true);
    juce::ColourGradient grad (juce::Colour (0xffff6b6b), centre.x - radius, centre.y,
                               juce::Colour (0xff6b8bff), centre.x + radius, centre.y, false);
    grad.addColour (0.5, accent);
    g.setGradientFill (grad);
    g.strokePath (value, juce::PathStrokeType (thick, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const float inner = radius - thick * 1.9f;
    g.setColour (panel.brighter (s.isMouseOverOrDragging() ? 0.12f : 0.05f));
    g.fillEllipse (juce::Rectangle<float> (inner * 2.0f, inner * 2.0f).withCentre (centre));

    const auto tip = centre.getPointOnCircumference (inner * 0.82f, angle);
    const auto base = centre.getPointOnCircumference (inner * 0.35f, angle);
    g.setColour (text);
    g.drawLine ({ base, tip }, juce::jmax (1.5f, thick * 0.5f));
}

void SpiralLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&,
                                              bool highlighted, bool down)
{
    const auto r = b.getLocalBounds().toFloat().reduced (1.0f);
    const float corner = r.getHeight() * 0.3f;
    auto c = b.getToggleState() ? accent : panel;
    if (highlighted) c = c.brighter (0.08f);
    if (down)        c = c.darker (0.1f);
    g.setColour (c);
    g.fillRoundedRectangle (r, corner);
}

void SpiralLookAndFeel::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box)
{
    const auto r = juce::Rectangle<float> (0, 0, (float) w, (float) h).reduced (1.0f);
    g.setColour (panel.brighter (box.isMouseOver() ? 0.08f : 0.0f));
    g.fillRoundedRectangle (r, r.getHeight() * 0.3f);

    const float a = r.getHeight() * 0.16f;
    const auto c = juce::Point<float> (r.getRight() - r.getHeight() * 0.45f, r.getCentreY());
    juce::Path p;
    p.addTriangle (c.x - a, c.y - a * 0.5f, c.x + a, c.y - a * 0.5f, c.x, c.y + a * 0.6f);
    g.setColour (dimText);
    g.fillPath (p);
}

juce::Font SpiralLookAndFeel::getComboBoxFont (juce::ComboBox& b)   { return uiFont ((float) b.getHeight() * 0.46f); }
juce::Font SpiralLookAndFeel::getTextButtonFont (juce::TextButton&, int h) { return uiFont ((float) h * 0.42f, true); }

void SpiralLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (box.getLocalBounds().reduced (box.getHeight() / 4, 0).withTrimmedRight (box.getHeight() / 2));
    label.setFont (getComboBoxFont (box));
}

juce::Label* SpiralLookAndFeel::createSliderTextBox (juce::Slider& s)
{
    auto* l = LookAndFeel_V4::createSliderTextBox (s);
    l->setColour (juce::Label::textColourId, text);
    l->setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
    l->setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    l->setJustificationType (juce::Justification::centred);
    l->setFont (uiFont (12.0f * uiScale));
    return l;
}

// =====================================================================================
// Spiral view
// =====================================================================================
void SpiralView::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    const float corner = area.getWidth() * 0.02f;

    juce::Path clip;
    clip.addRoundedRectangle (area, corner);
    g.saveState();
    g.reduceClipRegion (clip);

    g.fillAll (juce::Colours::black);
    const auto& img = renderer.getImage();
    if (img.isValid())
    {
        g.setImageResamplingQuality (juce::Graphics::mediumResamplingQuality);
        g.drawImage (img, area, juce::RectanglePlacement::stretchToFit);
    }

    // Note names around the outer turn (C at 12 o'clock, clockwise), as in the original UI.
    const auto c = area.getCentre();
    const float radius = area.getWidth() * 0.465f;
    const float fh = juce::jmax (9.0f, area.getWidth() * 0.026f);
    g.setFont (uiFont (fh, true));
    for (int k = 0; k < 12; ++k)
    {
        const float ang = juce::MathConstants<float>::twoPi * (float) k / 12.0f;
        const auto p = c.getPointOnCircumference (radius, ang);
        const auto box = juce::Rectangle<float> (fh * 2.2f, fh * 1.3f).withCentre (p);
        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.fillRoundedRectangle (box.reduced (fh * 0.25f, 0.0f), fh * 0.4f);
        g.setColour (juce::Colours::white.withAlpha (0.85f));
        g.drawText (noteNames[k], box, juce::Justification::centred, false);
    }

    g.restoreState();
    g.setColour (juce::Colours::white.withAlpha (0.06f));
    g.drawRoundedRectangle (area.reduced (0.5f), corner, 1.0f);
}

void SpiralView::mouseMove (const juce::MouseEvent& e)
{
    if (onHover)
        onHover (renderer.pitchAt (e.position.x / (double) juce::jmax (1, getWidth()),
                                   e.position.y / (double) juce::jmax (1, getHeight())));
}

void SpiralView::mouseExit (const juce::MouseEvent&)
{
    if (onHover)
        onHover ({});
}

// =====================================================================================
// Editor
// =====================================================================================
SpiralAudioProcessorEditor::SpiralAudioProcessorEditor (SpiralAudioProcessor& p)
    : AudioProcessorEditor (&p), spiralProcessor (p)
{
    setLookAndFeel (&lnf);
    auto& st = spiralProcessor.getState();

    gainParam   = st.getRawParameterValue (ParamIDs::gain);
    decayParam  = st.getRawParameterValue (ParamIDs::decay);
    tuningParam = st.getRawParameterValue (ParamIDs::tuning);
    colourParam = st.getRawParameterValue (ParamIDs::colourMode);
    bandParam   = st.getRawParameterValue (ParamIDs::bandStyle);
    freezeParam = st.getRawParameterValue (ParamIDs::freeze);

    addAndMakeVisible (spiralView);
    spiralView.onHover = [this] (const SpiralRenderer::PitchInfo& info) { setReadout (info); };

    auto setupKnob = [this] (juce::Slider& s, juce::Label& l, const juce::String& name)
    {
        s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        s.setTextBoxStyle (juce::Slider::TextBoxRight, false, 70, 20);
        s.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
        s.setVelocityBasedMode (false);
        s.setMouseDragSensitivity (220);
        addAndMakeVisible (s);
        l.setText (name, juce::dontSendNotification);
        l.setJustificationType (juce::Justification::centredLeft);
        addAndMakeVisible (l);
    };
    setupKnob (gainKnob, gainLabel, "COLOUR GAIN");
    setupKnob (decayKnob, decayLabel, "PERSISTENCE");
    gainKnob.setDoubleClickReturnValue (true, 1.0);
    decayKnob.setDoubleClickReturnValue (true, 0.0);

    tuningSlider.setSliderStyle (juce::Slider::LinearBar);
    tuningSlider.setTextValueSuffix (" Hz");
    tuningSlider.setDoubleClickReturnValue (true, 440.0);
    tuningSlider.setColour (juce::Slider::trackColourId, SpiralLookAndFeel::accent.withAlpha (0.35f));
    addAndMakeVisible (tuningSlider);
    tuningLabel.setText ("A4", juce::dontSendNotification);
    tuningLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (tuningLabel);

    colourModeBox.addItemList ({ "Frequency colours", "Stereo colours" }, 1);
    bandStyleBox.addItemList ({ "Smooth bands", "Sharp bands" }, 1);
    addAndMakeVisible (colourModeBox);
    addAndMakeVisible (bandStyleBox);

    freezeButton.setClickingTogglesState (true);
    addAndMakeVisible (freezeButton);

    gainAtt   = std::make_unique<SliderAttachment> (st, ParamIDs::gain, gainKnob);
    decayAtt  = std::make_unique<SliderAttachment> (st, ParamIDs::decay, decayKnob);
    tuningAtt = std::make_unique<SliderAttachment> (st, ParamIDs::tuning, tuningSlider);
    colourAtt = std::make_unique<ComboAttachment> (st, ParamIDs::colourMode, colourModeBox);
    bandAtt   = std::make_unique<ComboAttachment> (st, ParamIDs::bandStyle, bandStyleBox);
    freezeAtt = std::make_unique<ButtonAttachment> (st, ParamIDs::freeze, freezeButton);

    // Scalable, fixed aspect ratio.
    setResizable (true, true);
    if (auto* c = getConstrainer())
    {
        c->setFixedAspectRatio ((double) baseWidth / (double) baseHeight);
        c->setSizeLimits (baseWidth * 6 / 10, baseHeight * 6 / 10, baseWidth * 4, baseHeight * 4);
    }

    const auto saved = spiralProcessor.savedEditorSize;
    if (saved.x >= baseWidth * 6 / 10 && saved.y > 0)
        setSize (saved.x, saved.y);
    else
        setSize (baseWidth, baseHeight);

    spiralProcessor.setEditorOpen (true);
    analyzer.configure (spiralProcessor.getAnalysisSampleRate());

    vblank = std::make_unique<juce::VBlankAttachment> (this, [this] (double t) { onFrame (t); });
}

SpiralAudioProcessorEditor::~SpiralAudioProcessorEditor()
{
    vblank.reset();
    spiralProcessor.setEditorOpen (false);
    setLookAndFeel (nullptr);
}

SpiralAnalyzer::Settings SpiralAudioProcessorEditor::readSettings() const
{
    SpiralAnalyzer::Settings s;
    s.gain       = gainParam->load (std::memory_order_relaxed);
    s.decay      = decayParam->load (std::memory_order_relaxed);
    s.colourMode = (int) colourParam->load (std::memory_order_relaxed);
    s.freeze     = freezeParam->load (std::memory_order_relaxed) > 0.5f;
    return s;
}

void SpiralAudioProcessorEditor::updateGeometryIfNeeded (double nowSec)
{
    const float scale = (float) juce::Component::getApproximateScaleFactorForComponent (&spiralView);
    const int physical = juce::roundToInt ((float) spiralView.getWidth() * juce::jmax (1.0f, scale));

    SpiralRenderer::Geometry g;
    g.size       = juce::jlimit (128, 1024, physical);   // cap the cost; larger sizes are upscaled
    g.fftSize    = analyzer.getFftSize();
    g.sampleRate = analyzer.getSampleRate();
    g.a4         = tuningParam->load (std::memory_order_relaxed);
    g.bandStyle  = (int) bandParam->load (std::memory_order_relaxed);

    if (g == renderer.getGeometry())
        return;

    // First build: do it now. Later changes are debounced so live resizing stays smooth.
    if (! renderer.getImage().isValid())
    {
        renderer.setGeometry (g);
        return;
    }

    if (! (g == pendingGeometry))
    {
        pendingGeometry = g;
        pendingSince = nowSec;
        return;
    }

    if (nowSec - pendingSince > 0.12)
        renderer.setGeometry (g);
}

void SpiralAudioProcessorEditor::onFrame (double timestampSec)
{
    // At most about 60 analysis frames per second, even on 120/144 Hz displays.
    if (timestampSec - lastFrameTime < 1.0 / 62.0)
        return;

    if (lastFrameTime > 0.0)
        fpsEstimate = 0.9 * fpsEstimate + 0.1 / juce::jmax (1.0e-3, timestampSec - lastFrameTime);
    lastFrameTime = timestampSec;

    analyzer.configure (spiralProcessor.getAnalysisSampleRate());
    updateGeometryIfNeeded (timestampSec);

    if (analyzer.update (spiralProcessor.getTap(), readSettings()))
    {
        renderer.render (analyzer.getColours());
        spiralView.repaint();
    }
}

void SpiralAudioProcessorEditor::setReadout (const SpiralRenderer::PitchInfo& info)
{
    juce::String s;
    if (info.valid)
    {
        s << (info.frequency < 100.0 ? juce::String (info.frequency, 1) : juce::String (juce::roundToInt (info.frequency)))
          << " Hz   " << noteNames[info.noteIndex] << info.octave << "  "
          << (info.cents >= 0 ? "+" : "") << info.cents << " ct";
    }

    if (s != readout)
    {
        readout = s;
        repaint (headerArea);
    }
}

void SpiralAudioProcessorEditor::paint (juce::Graphics& g)
{
    const float s = (float) getWidth() / (float) baseWidth;
    g.fillAll (SpiralLookAndFeel::background);

    // Header
    auto h = headerArea.toFloat();
    g.setColour (SpiralLookAndFeel::text);
    g.setFont (uiFont (17.0f * s, true));
    g.drawText ("MODERN SPIRAL", h.withTrimmedLeft (16.0f * s), juce::Justification::centredLeft, false);

    const bool hint = readout.isEmpty();
    g.setColour (hint ? SpiralLookAndFeel::dimText : SpiralLookAndFeel::accent);
    g.setFont (uiFont (14.0f * s, ! hint));
    g.drawText (hint ? juce::String ("hover the spiral for pitch") : readout,
                h.withTrimmedRight (16.0f * s), juce::Justification::centredRight, false);

    // Footer panel
    g.setColour (SpiralLookAndFeel::panel.withAlpha (0.6f));
    g.fillRoundedRectangle (footerArea.toFloat().reduced (10.0f * s, 6.0f * s), 10.0f * s);
}

void SpiralAudioProcessorEditor::resized()
{
    const float s = (float) getWidth() / (float) baseWidth;
    lnf.uiScale = s;
    spiralProcessor.savedEditorSize = { getWidth(), getHeight() };

    auto area = getLocalBounds();
    headerArea = area.removeFromTop (juce::roundToInt (40.0f * s));
    footerArea = area.removeFromBottom (juce::roundToInt (78.0f * s));

    const int margin = juce::roundToInt (14.0f * s);
    auto spiralArea = area.reduced (margin, juce::roundToInt (2.0f * s));
    const int side = juce::jmin (spiralArea.getWidth(), spiralArea.getHeight());
    spiralView.setBounds (spiralArea.withSizeKeepingCentre (side, side));

    auto f = footerArea.reduced (juce::roundToInt (20.0f * s), juce::roundToInt (12.0f * s));
    const int knob = f.getHeight();
    const int textW = juce::roundToInt (62.0f * s);
    const int labelH = juce::roundToInt (16.0f * s);

    auto placeKnob = [&] (juce::Slider& k, juce::Label& l, juce::Rectangle<int> cell)
    {
        l.setFont (uiFont (11.0f * s, true));
        l.setBounds (cell.removeFromTop (labelH).withTrimmedLeft (knob));
        k.setTextBoxStyle (juce::Slider::TextBoxRight, false, textW, juce::roundToInt (20.0f * s));
        k.setBounds (cell.getX(), f.getY(), knob + textW, knob);
        k.sendLookAndFeelChange();   // refresh the text box font for the new scale
    };

    const int cellW = juce::roundToInt (150.0f * s);
    placeKnob (gainKnob, gainLabel, f.removeFromLeft (cellW));
    f.removeFromLeft (juce::roundToInt (8.0f * s));
    placeKnob (decayKnob, decayLabel, f.removeFromLeft (cellW));
    f.removeFromLeft (juce::roundToInt (12.0f * s));

    auto right = f;
    const int rowH = (right.getHeight() - juce::roundToInt (6.0f * s)) / 2;
    auto row1 = right.removeFromTop (rowH);
    right.removeFromTop (juce::roundToInt (6.0f * s));
    auto row2 = right;

    const int half = (row1.getWidth() - juce::roundToInt (6.0f * s)) / 2;
    colourModeBox.setBounds (row1.removeFromLeft (half));
    bandStyleBox.setBounds (row1.removeFromRight (half));

    freezeButton.setBounds (row2.removeFromRight (half));
    row2.removeFromRight (juce::roundToInt (6.0f * s));
    tuningLabel.setFont (uiFont (11.0f * s, true));
    tuningLabel.setBounds (row2.removeFromLeft (juce::roundToInt (26.0f * s)));
    tuningSlider.setBounds (row2.withTrimmedLeft (juce::roundToInt (4.0f * s)));
}
