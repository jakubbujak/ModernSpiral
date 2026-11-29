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
// Look and feel: light panel like the original, flat modern details.
// =====================================================================================
const juce::Colour SpiralLookAndFeel::panelTop    { 0xffeff0f2 };
const juce::Colour SpiralLookAndFeel::panelBottom { 0xffd6d8dc };
const juce::Colour SpiralLookAndFeel::ink         { 0xff222428 };
const juce::Colour SpiralLookAndFeel::dimInk      { 0xff7a7f88 };
const juce::Colour SpiralLookAndFeel::accent      { 0xfff28a1f };
const juce::Colour SpiralLookAndFeel::card        { 0xfff7f8f9 };

SpiralLookAndFeel::SpiralLookAndFeel()
{
    setColour (juce::Slider::textBoxTextColourId, ink);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::trackColourId, accent);
    setColour (juce::Slider::backgroundColourId, juce::Colour (0xffd9dbdf));
    setColour (juce::Slider::thumbColourId, accent);
    setColour (juce::Label::textColourId, dimInk);
    setColour (juce::ComboBox::textColourId, ink);
    setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xffe6e8eb));
    setColour (juce::ComboBox::outlineColourId, juce::Colours::transparentBlack);
    setColour (juce::ComboBox::arrowColourId, dimInk);
    setColour (juce::PopupMenu::backgroundColourId, card);
    setColour (juce::PopupMenu::textColourId, ink);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, accent.withAlpha (0.2f));
    setColour (juce::PopupMenu::highlightedTextColourId, ink);
    setColour (juce::TextButton::textColourOffId, ink);
    setColour (juce::TextButton::textColourOnId, juce::Colours::white);
}

void SpiralLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                                          float startAngle, float endAngle, juce::Slider& s)
{
    const auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h);
    const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f - 1.0f;
    const auto c = bounds.getCentre();
    const float angle = startAngle + pos * (endAngle - startAngle);
    const float ring = radius * 0.16f;

    // Orange value ring (the original knob has an orange rim).
    juce::Path track, value;
    track.addCentredArc (c.x, c.y, radius - ring * 0.5f, radius - ring * 0.5f, 0.0f, startAngle, endAngle, true);
    value.addCentredArc (c.x, c.y, radius - ring * 0.5f, radius - ring * 0.5f, 0.0f, startAngle, angle, true);
    const juce::PathStrokeType stroke (ring, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    g.setColour (juce::Colour (0xff2a2c30));
    g.strokePath (track, stroke);
    g.setColour (accent);
    g.strokePath (value, stroke);

    // Dark body.
    const float body = radius - ring * 1.6f;
    const auto bodyRect = juce::Rectangle<float> (body * 2.0f, body * 2.0f).withCentre (c);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff3b3e44), c.x, c.y - body,
                                             juce::Colour (0xff111214), c.x, c.y + body, false));
    g.fillEllipse (bodyRect);
    g.setColour (juce::Colours::white.withAlpha (s.isMouseOverOrDragging() ? 0.18f : 0.08f));
    g.drawEllipse (bodyRect.reduced (0.5f), 1.0f);

    // Pointer dot.
    const auto dot = c.getPointOnCircumference (body * 0.78f, angle);
    g.setColour (accent);
    g.fillEllipse (juce::Rectangle<float> (ring * 0.7f, ring * 0.7f).withCentre (dot));

    // Value in the middle, like the original ("2.9").
    const double v = s.getValue();
    g.setColour (juce::Colours::white.withAlpha (0.92f));
    g.setFont (uiFont (body * 0.52f, true));
    g.drawText (juce::String (v, v < 10.0 ? 1 : 0), bodyRect, juce::Justification::centred, false);
}

void SpiralLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float,
                                          float, juce::Slider::SliderStyle style, juce::Slider& s)
{
    if (style == juce::Slider::LinearBar)
    {
        const auto r = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h);
        g.setColour (findColour (juce::ComboBox::backgroundColourId));
        g.fillRoundedRectangle (r, r.getHeight() * 0.3f);
        g.setColour (accent.withAlpha (0.35f));
        g.fillRoundedRectangle (r.withRight (pos), r.getHeight() * 0.3f);
        return;
    }

    const auto r = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h);
    const float th = juce::jmax (3.0f, r.getHeight() * 0.18f);
    const auto track = r.withSizeKeepingCentre (r.getWidth(), th);
    g.setColour (findColour (juce::Slider::backgroundColourId));
    g.fillRoundedRectangle (track, th * 0.5f);
    g.setColour (accent);
    g.fillRoundedRectangle (track.withRight (pos), th * 0.5f);
    const float knob = th * 3.0f;
    g.setColour (juce::Colours::white);
    g.fillEllipse (juce::Rectangle<float> (knob, knob).withCentre ({ pos, r.getCentreY() }));
    g.setColour (accent.withAlpha (s.isMouseOverOrDragging() ? 1.0f : 0.8f));
    g.drawEllipse (juce::Rectangle<float> (knob, knob).withCentre ({ pos, r.getCentreY() }), 1.5f);
}

void SpiralLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&,
                                              bool highlighted, bool down)
{
    const auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    auto c = b.getToggleState() ? accent : findColour (juce::ComboBox::backgroundColourId);
    if (highlighted) c = c.brighter (0.06f);
    if (down)        c = c.darker (0.08f);
    g.setColour (c);
    g.fillRoundedRectangle (r, r.getHeight() * 0.3f);
}

void SpiralLookAndFeel::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box)
{
    const auto r = juce::Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
    g.setColour (findColour (juce::ComboBox::backgroundColourId).darker (box.isMouseOver() ? 0.04f : 0.0f));
    g.fillRoundedRectangle (r, r.getHeight() * 0.3f);

    const float a = r.getHeight() * 0.14f;
    const auto c = juce::Point<float> (r.getRight() - r.getHeight() * 0.45f, r.getCentreY());
    juce::Path p;
    p.addTriangle (c.x - a, c.y - a * 0.5f, c.x + a, c.y - a * 0.5f, c.x, c.y + a * 0.6f);
    g.setColour (dimInk);
    g.fillPath (p);
}

juce::Font SpiralLookAndFeel::getComboBoxFont (juce::ComboBox& b)                 { return uiFont ((float) b.getHeight() * 0.46f); }
juce::Font SpiralLookAndFeel::getTextButtonFont (juce::TextButton&, int h)        { return uiFont ((float) h * 0.46f, true); }
juce::Font SpiralLookAndFeel::getLabelFont (juce::Label& l)                       { return uiFont ((float) l.getHeight() * 0.62f, true); }

void SpiralLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (box.getLocalBounds().reduced (box.getHeight() / 4, 0).withTrimmedRight (box.getHeight() / 2));
    label.setFont (getComboBoxFont (box));
}

// =====================================================================================
// Cog button
// =====================================================================================
void CogButton::paintButton (juce::Graphics& g, bool highlighted, bool)
{
    const auto r = getLocalBounds().toFloat().reduced (2.0f);
    const auto c = r.getCentre();
    const float ro = r.getWidth() * 0.5f, ri = ro * 0.72f;

    juce::Path gear;
    constexpr int teeth = 8;
    for (int i = 0; i < teeth * 2; ++i)
    {
        const float a0 = juce::MathConstants<float>::twoPi * (float) i / (float) (teeth * 2);
        const float a1 = juce::MathConstants<float>::twoPi * (float) (i + 1) / (float) (teeth * 2);
        const float rad = (i % 2 == 0) ? ro : ri;
        const auto p0 = c.getPointOnCircumference (rad, a0);
        const auto p1 = c.getPointOnCircumference (rad, a1);
        if (i == 0) gear.startNewSubPath (p0); else gear.lineTo (p0);
        gear.lineTo (p1);
    }
    gear.closeSubPath();
    gear.addEllipse (juce::Rectangle<float> (ro * 0.7f, ro * 0.7f).withCentre (c));
    gear.setUsingNonZeroWinding (false);

    auto col = getToggleState() ? SpiralLookAndFeel::accent : SpiralLookAndFeel::dimInk;
    g.setColour (highlighted ? col.darker (0.2f) : col);
    g.fillPath (gear);
}

// =====================================================================================
// Settings panel
// =====================================================================================
SettingsPanel::SettingsPanel (juce::AudioProcessorValueTreeState& st)
{
    decaySlider.setSliderStyle (juce::Slider::LinearHorizontal);
    decaySlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 48, 18);
    decaySlider.setDoubleClickReturnValue (true, 0.0);
    decayLabel.setText ("Persistence", juce::dontSendNotification);

    tuningSlider.setSliderStyle (juce::Slider::LinearBar);
    tuningSlider.setTextValueSuffix (" Hz");
    tuningSlider.setDoubleClickReturnValue (true, 440.0);
    tuningLabel.setText ("A4", juce::dontSendNotification);

    colourModeBox.addItemList ({ "Frequency colours", "Stereo colours" }, 1);
    bandStyleBox.addItemList ({ "Smooth bands", "Sharp bands" }, 1);
    freezeButton.setClickingTogglesState (true);

    for (auto* c : std::initializer_list<juce::Component*> { &decaySlider, &decayLabel, &tuningSlider, &tuningLabel,
                                                             &colourModeBox, &bandStyleBox, &freezeButton })
        addAndMakeVisible (c);

    decayAtt  = std::make_unique<SliderAttachment> (st, ParamIDs::decay, decaySlider);
    tuningAtt = std::make_unique<SliderAttachment> (st, ParamIDs::tuning, tuningSlider);
    colourAtt = std::make_unique<ComboAttachment> (st, ParamIDs::colourMode, colourModeBox);
    bandAtt   = std::make_unique<ComboAttachment> (st, ParamIDs::bandStyle, bandStyleBox);
    freezeAtt = std::make_unique<ButtonAttachment> (st, ParamIDs::freeze, freezeButton);
}

void SettingsPanel::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (juce::Colours::black.withAlpha (0.18f));
    g.fillRoundedRectangle (r.translated (0.0f, 2.0f), 10.0f);
    g.setColour (SpiralLookAndFeel::card);
    g.fillRoundedRectangle (r, 10.0f);
}

void SettingsPanel::resized()
{
    auto r = getLocalBounds().reduced (12, 10);
    const int rowH = (r.getHeight() - 16) / 3;

    auto row = r.removeFromTop (rowH);
    decayLabel.setBounds (row.removeFromLeft (row.getWidth() * 3 / 10));
    decaySlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, row.getHeight() * 2, row.getHeight() - 4);
    decaySlider.setBounds (row);

    r.removeFromTop (8);
    row = r.removeFromTop (rowH);
    const int half = (row.getWidth() - 8) / 2;
    colourModeBox.setBounds (row.removeFromLeft (half));
    bandStyleBox.setBounds (row.removeFromRight (half));

    r.removeFromTop (8);
    row = r.removeFromTop (rowH);
    freezeButton.setBounds (row.removeFromRight (half));
    row.removeFromRight (8);
    tuningLabel.setBounds (row.removeFromLeft (row.getHeight()));
    tuningSlider.setBounds (row);
}

// =====================================================================================
// Editor
// =====================================================================================
SpiralAudioProcessorEditor::SpiralAudioProcessorEditor (SpiralAudioProcessor& p)
    : AudioProcessorEditor (&p), spiralProcessor (p), settingsPanel (p.getState())
{
    setLookAndFeel (&lnf);
    setOpaque (false);   // the spiral disc is a hole through which the OpenGL picture shows
    auto& st = spiralProcessor.getState();

    tuningParam = st.getRawParameterValue (ParamIDs::tuning);
    watchedParams = { st.getRawParameterValue (ParamIDs::gain),   st.getRawParameterValue (ParamIDs::decay),
                      tuningParam,                                 st.getRawParameterValue (ParamIDs::colourMode),
                      st.getRawParameterValue (ParamIDs::bandStyle), st.getRawParameterValue (ParamIDs::freeze) };

    gainKnob.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    gainKnob.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    gainKnob.setRotaryParameters (juce::MathConstants<float>::pi * 1.2f, juce::MathConstants<float>::pi * 2.8f, true);
    gainKnob.setMouseDragSensitivity (220);
    gainKnob.setDoubleClickReturnValue (true, 1.0);
    gainKnob.setPopupDisplayEnabled (true, true, this);
    addAndMakeVisible (gainKnob);
    gainAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (st, ParamIDs::gain, gainKnob);

    cogButton.setTooltip ("More settings");
    cogButton.onClick = [this] { settingsPanel.setVisible (cogButton.getToggleState()); };
    addAndMakeVisible (cogButton);
    addChildComponent (settingsPanel);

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

    // All spiral work happens on JUCE's OpenGL thread. Components are painted only when they
    // change, then composited on top of the GL picture.
    glContext.setOpenGLVersionRequired (juce::OpenGLContext::openGL3_2);
    glContext.setRenderer (&spiralGL);
    glContext.setComponentPaintingEnabled (true);
    glContext.setContinuousRepainting (false);
    glContext.attachTo (*this);

    startTimerHz (60);
}

SpiralAudioProcessorEditor::~SpiralAudioProcessorEditor()
{
    stopTimer();
    glContext.detach();
    spiralProcessor.setEditorOpen (false);
    setLookAndFeel (nullptr);
}

float SpiralAudioProcessorEditor::settingsFingerprint() const noexcept
{
    float f = 0.0f, k = 1.0f;
    for (auto* p : watchedParams)
    {
        f += p->load (std::memory_order_relaxed) * k;
        k *= 1.618f;
    }
    return f;
}

void SpiralAudioProcessorEditor::timerCallback()
{
    // The message thread only decides whether a frame is worth rendering.
    const auto wp = spiralProcessor.getTap().getWritePosition();
    const bool newAudio = wp != lastWritePos;
    lastWritePos = wp;

    const float fp = settingsFingerprint();
    const bool settingsChanged = ! juce::exactlyEqual (fp, lastFingerprint);
    lastFingerprint = fp;

    if (settingsChanged || spiralGL.wantsFrames())
    {
        idleTicks = 0;
        glContext.triggerRepaint();
    }
    else if (newAudio && ++idleTicks >= 4)   // idle or silent: probe at 15 Hz only
    {
        idleTicks = 0;
        glContext.triggerRepaint();
    }
}

void SpiralAudioProcessorEditor::setReadout (const spiral::PitchInfo& info)
{
    juce::String s;
    if (info.valid)
    {
        s << (info.frequency < 100.0 ? juce::String (info.frequency, 1) : juce::String (juce::roundToInt (info.frequency)))
          << " Hz    " << noteNames[info.noteIndex] << info.octave << "  "
          << (info.cents >= 0 ? "+" : "") << info.cents << " ct";
    }

    if (s != readout)
    {
        readout = s;
        repaint (readoutArea.getSmallestIntegerContainer());
    }
}

void SpiralAudioProcessorEditor::mouseMove (const juce::MouseEvent& e)
{
    const auto c = spiralSquare.getCentre();
    const float r = spiralSquare.getWidth() * 0.5f;
    if (e.position.getDistanceFrom (c) > r)
    {
        setReadout ({});
        return;
    }

    setReadout (spiral::pitchAt ((e.position.x - spiralSquare.getX()) / spiralSquare.getWidth(),
                                 (e.position.y - spiralSquare.getY()) / spiralSquare.getHeight(),
                                 tuningParam->load (std::memory_order_relaxed)));
}

void SpiralAudioProcessorEditor::mouseExit (const juce::MouseEvent&)
{
    setReadout ({});
}

void SpiralAudioProcessorEditor::paint (juce::Graphics& g)
{
    // Painted only on resize / readout change, never per frame.
    const float s = (float) getWidth() / (float) baseWidth;
    const auto bounds = getLocalBounds().toFloat();
    const auto c = spiralSquare.getCentre();
    const float R = spiralSquare.getWidth() * 0.5f;
    const auto disc = juce::Rectangle<float> (R * 2.0f, R * 2.0f).withCentre (c);

    // Panel with a round hole for the spiral.
    {
        juce::Path panel;
        panel.addRectangle (bounds);
        panel.addEllipse (disc.reduced (1.0f));
        panel.setUsingNonZeroWinding (false);
        g.setGradientFill (juce::ColourGradient (SpiralLookAndFeel::panelTop, 0.0f, 0.0f,
                                                 SpiralLookAndFeel::panelBottom, 0.0f, bounds.getBottom(), false));
        g.fillPath (panel);
    }

    // Bezel: soft drop shadow, dark rim with a top highlight (the original's round frame).
    const float rimW = R * 0.075f;
    const auto outer = disc.expanded (rimW);
    {
        juce::Path rim;
        rim.addEllipse (outer);
        rim.addEllipse (disc);
        rim.setUsingNonZeroWinding (false);

        juce::Path shadowShape;
        shadowShape.addEllipse (outer.translated (0.0f, R * 0.02f));
        juce::DropShadow (juce::Colours::black.withAlpha (0.35f), juce::roundToInt (R * 0.06f), {}).drawForPath (g, shadowShape);

        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff4a4d53), c.x, outer.getY(),
                                                 juce::Colour (0xff050506), c.x, outer.getBottom(), false));
        g.fillPath (rim);
        g.setColour (juce::Colours::white.withAlpha (0.22f));
        g.drawEllipse (outer.reduced (0.75f), 1.2f * s);
        g.setColour (juce::Colours::black.withAlpha (0.8f));
        g.drawEllipse (disc, 1.5f * s);
    }

    // Inner vignette: the spiral fades into the black ring that carries the note names.
    {
        juce::ColourGradient vignette (juce::Colours::transparentBlack, c.x, c.y,
                                       juce::Colours::black, c.x + R, c.y, true);
        vignette.addColour (0.80, juce::Colours::transparentBlack);
        vignette.addColour (0.90, juce::Colours::black.withAlpha (0.75f));
        g.setGradientFill (vignette);
        g.fillEllipse (disc);
    }

    // Faint spokes and note names (C at 12 o'clock, clockwise).
    {
        const float fh = 13.0f * s;
        g.setFont (uiFont (fh, true));
        for (int k = 0; k < 12; ++k)
        {
            const float ang = juce::MathConstants<float>::twoPi * (float) k / 12.0f;
            g.setColour (juce::Colours::white.withAlpha (0.10f));
            g.drawLine ({ c.getPointOnCircumference (R * 0.06f, ang), c.getPointOnCircumference (R * 0.86f, ang) }, 1.0f * s);

            const auto p = c.getPointOnCircumference (R * 0.935f, ang);
            g.setColour (juce::Colours::white.withAlpha (0.88f));
            g.drawText (noteNames[k], juce::Rectangle<float> (fh * 2.4f, fh * 1.4f).withCentre (p),
                        juce::Justification::centred, false);
        }
    }

    // Logo (top-left) and pitch readout (top-right).
    g.setColour (SpiralLookAndFeel::dimInk);
    g.setFont (uiFont (10.5f * s, true));
    g.drawText ("MODERN", juce::Rectangle<float> (20.0f * s, 12.0f * s, 160.0f * s, 12.0f * s),
                juce::Justification::centredLeft, false);
    g.setColour (SpiralLookAndFeel::ink);
    g.setFont (uiFont (24.0f * s, true));
    g.drawText ("SPIRAL", juce::Rectangle<float> (18.5f * s, 22.0f * s, 160.0f * s, 26.0f * s),
                juce::Justification::centredLeft, false);

    if (readout.isNotEmpty())
    {
        g.setColour (SpiralLookAndFeel::ink);
        g.setFont (uiFont (14.0f * s, true));
        g.drawText (readout, readoutArea, juce::Justification::centredRight, false);
    }

    // Knob card (bottom-right, overlapping the bezel like the original).
    g.setColour (juce::Colours::black.withAlpha (0.18f));
    g.fillRoundedRectangle (knobCard.translated (0.0f, 2.0f * s), 9.0f * s);
    g.setColour (SpiralLookAndFeel::card);
    g.fillRoundedRectangle (knobCard, 9.0f * s);
    g.setColour (SpiralLookAndFeel::ink);
    g.setFont (uiFont (10.5f * s, true));
    g.drawText ("Visualisation", knobCard.withHeight (18.0f * s), juce::Justification::centred, false);
    g.setColour (SpiralLookAndFeel::dimInk);
    g.drawText ("Colour Gain", knobCard.withTrimmedTop (knobCard.getHeight() - 18.0f * s),
                juce::Justification::centred, false);
}

void SpiralAudioProcessorEditor::resized()
{
    const float s = (float) getWidth() / (float) baseWidth;
    lnf.uiScale = s;
    spiralProcessor.savedEditorSize = { getWidth(), getHeight() };

    // Spiral square: 500 px at base size (original: 512 px in a 576 x 592 window).
    const float side = 500.0f * s;
    spiralSquare = { ((float) getWidth() - side) * 0.5f, 74.0f * s, side, side };
    spiralGL.setLayout (spiralSquare.getSmallestIntegerContainer(), getWidth(), getHeight());

    readoutArea = { (float) getWidth() * 0.45f, 16.0f * s, (float) getWidth() * 0.55f - 20.0f * s, 26.0f * s };

    knobCard = { (float) getWidth() - 108.0f * s, (float) getHeight() - 120.0f * s, 94.0f * s, 108.0f * s };
    gainKnob.setBounds (knobCard.reduced (12.0f * s, 20.0f * s).getSmallestIntegerContainer());

    const int cog = juce::roundToInt (26.0f * s);
    cogButton.setBounds (juce::roundToInt (16.0f * s), getHeight() - cog - juce::roundToInt (14.0f * s), cog, cog);
    settingsPanel.setBounds (juce::roundToInt (14.0f * s), cogButton.getY() - juce::roundToInt (128.0f * s),
                             juce::roundToInt (270.0f * s), juce::roundToInt (120.0f * s));
}
