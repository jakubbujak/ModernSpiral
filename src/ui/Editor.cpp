#include "Editor.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace ms::ui
{
namespace
{
constexpr float PI = 3.14159265358979f;
constexpr float TWO_PI = 6.28318530718f;
constexpr float knobA0 = 1.25f * PI, knobSweep = 1.5f * PI;   // 7:30 .. 4:30

const Color accent   = Color::hex (0xFF7417);
const Color accentHi = Color::hex (0xFFB13B);
const Color black    = Color::hex (0x000000);
const Color white    = Color::hex (0xFFFFFF);
const Color good     = Color::hex (0x22A45D);

const Editor::Theme kLight {
    Color::hex (0xF3F4F6), Color::hex (0xD2D5DA), Color::hex (0xFFFFFF, 0.85f),
    Color::hex (0x15171B), Color::hex (0x59606A), Color::hex (0x959CA6),
    Color::hex (0xFDFDFD), Color::hex (0xF0F1F3), Color::hex (0x000000, 0.07f),
    Color::hex (0xE8EAEE), Color::hex (0xDCDFE4),
    Color::hex (0x62666E), Color::hex (0x060607), Color::hex (0xFFFFFF, 0.55f),
    Color::hex (0xFFFFFF), Color::hex (0xEDEFF2), Color::hex (0x16181C, 0.93f), Color::hex (0xFFFFFF),
    1.0f };

const Editor::Theme kDark {
    Color::hex (0x1D2025), Color::hex (0x0C0D10), Color::hex (0xFFFFFF, 0.06f),
    Color::hex (0xECEFF4), Color::hex (0xA5ACB7), Color::hex (0x6A727E),
    Color::hex (0x23272D), Color::hex (0x1A1D22), Color::hex (0xFFFFFF, 0.07f),
    Color::hex (0x2C3037), Color::hex (0x353A42),
    Color::hex (0x41454D), Color::hex (0x020203), Color::hex (0xFFFFFF, 0.22f),
    Color::hex (0x2B2F36), Color::hex (0x202329), Color::hex (0x0B0C0E, 0.95f), Color::hex (0x15171B),
    1.8f };

float approach (float v, float target, float dt, float speed) { return v + (target - v) * (1.0f - std::exp (-dt * speed)); }

std::string fmt (const char* f, double v)
{
    char b[64];
    std::snprintf (b, sizeof b, f, v);
    return b;
}

std::string hzText (double f) { return f < 100.0 ? fmt ("%.1f Hz", f) : fmt ("%.0f Hz", f); }
std::string centsText (int c) { char b[16]; std::snprintf (b, sizeof b, "%+d ct", c); return b; }
} // namespace

Editor::Editor (SpiralCore& c) : core (c) {}

const Editor::Theme& Editor::theme() const { return param (kTheme) > 0.5f ? kDark : kLight; }

// ======================================================================================
// UI thread
// ======================================================================================
void Editor::constrain (int& w, int& h) noexcept
{
    float s = std::min ((float) w / (float) baseW, (float) h / (float) baseH);
    if (! (s > 0.0f) || ! std::isfinite (s)) s = 1.0f;
    s = std::clamp (s, minScale, maxScale);
    w = (int) std::lround (baseW * s);
    h = (int) std::lround (baseH * s);
}

void Editor::setSize (int w, int h, float scale) noexcept
{
    reqW.store (std::max (1, w));
    reqH.store (std::max (1, h));
    reqScale.store (std::max (0.5f, scale));
}

void Editor::pushEvent (const InputEvent& e)
{
    std::lock_guard<std::mutex> g (queueLock);
    if (e.type == InputEvent::Move && ! events.empty() && events.back().type == InputEvent::Move)
        events.back() = e;
    else
        events.push_back (e);
}

bool Editor::popCommand (UiCommand& out)
{
    std::lock_guard<std::mutex> g (queueLock);
    if (commands.empty()) return false;
    out = commands.front();
    commands.pop_front();
    return true;
}

void Editor::command (const UiCommand& c)
{
    std::lock_guard<std::mutex> g (queueLock);
    commands.push_back (c);
}

void Editor::beginEdit (uint32_t id) { command ({ UiCommand::BeginEdit, id, 0.0 }); }
void Editor::endEdit (uint32_t id)
{
    command ({ UiCommand::EndEdit, id, 0.0 });
    command ({ UiCommand::SavePrefs, id, 0.0 });   // new instances inherit the last settings
}
void Editor::performEdit (uint32_t id, double plain)
{
    plain = clampPlain (id, plain);
    core.params.set (id, plain);
    command ({ UiCommand::PerformEdit, id, plain });
}
void Editor::edit (uint32_t id, double plain) { beginEdit (id); performEdit (id, plain); endEdit (id); }

// ======================================================================================
// Render thread
// ======================================================================================
bool Editor::initGL()
{
    glReady = r.init() && spiral.init();
    curScale = 0.0f;
    staticDirty = needsDraw = true;
    return glReady;
}

void Editor::shutdownGL()
{
    r.deleteLayer (backLayer);
    r.deleteLayer (frontLayer);
    spiral.shutdown();
    r.shutdown();
    glReady = false;
}

void Editor::computeLayout()
{
    const float s = (float) curW / (float) baseW;
    L.s = s;
    L.W = (float) curW;
    L.H = (float) curH;

    // Original proportions: 512 px spiral in a 576 x 592 window, disc centred.
    L.R = 252.0f * s;
    L.cx = L.W * 0.5f;
    L.cy = L.H * 0.5f;
    L.bezel = 15.0f * s;

    L.knobCard = { L.W - 94 * s, L.H - 112 * s, 76 * s, 98 * s };
    L.knobX = L.knobCard.cx();
    L.knobY = L.knobCard.y + 50 * s;
    L.knobR = 25 * s;
    L.gainField = { L.knobX - 30 * s, L.knobY - 11 * s, 60 * s, 22 * s };

    const float b = 28 * s;
    L.freezeBtn = { 18 * s, L.H - 18 * s - b, b, b };
    L.settingsBtn = { 18 * s + b + 8 * s, L.H - 18 * s - b, b, b };
    L.popover = { 14 * s, L.H - 56 * s - 214 * s, 276 * s, 214 * s };
    L.grip = { L.W - 15 * s, L.H - 15 * s, 13 * s, 13 * s };

    const Rect& p = L.popover;
    const float cx0 = p.x + 104 * s, cw = p.w - 104 * s - 14 * s;
    L.segColour  = { cx0, p.y + 38 * s, cw, 26 * s };
    L.segBands   = { cx0, p.y + 70 * s, cw, 26 * s };
    L.segTheme   = { cx0, p.y + 102 * s, cw, 26 * s };
    L.decayTrack = { cx0 + 7 * s, p.y + 147 * s, cw - 14 * s - 40 * s, 4 * s };
    L.decayValue = { L.decayTrack.right() + 8 * s, p.y + 138 * s, cw - (L.decayTrack.right() + 8 * s - cx0), 22 * s };
    L.tuneMinus  = { cx0, p.y + 174 * s, 26 * s, 26 * s };
    L.tunePlus   = { cx0 + cw - 26 * s, p.y + 174 * s, 26 * s, 26 * s };
    L.tuneValue  = { cx0 + 30 * s, p.y + 174 * s, cw - 60 * s, 26 * s };
}

bool Editor::inDisc (float x, float y) const
{
    const float dx = x - L.cx, dy = y - L.cy;
    return dx * dx + dy * dy <= L.R * L.R;
}

Rect Editor::fieldRect (Field f) const
{
    switch (f)
    {
        case Field::Gain: return L.gainField;
        case Field::Decay: return L.decayValue;
        case Field::Tuning: return L.tuneValue;
        default: return {};
    }
}

void Editor::startEditing (Field f)
{
    if (editing != Field::None) commitEditing (true);
    editing = f;
    editSelectAll = true;
    switch (f)
    {
        case Field::Gain:   editText = fmt ("%.2f", param (kGain)); break;
        case Field::Decay:  editText = fmt ("%.0f", param (kDecay) * 100.0); break;
        case Field::Tuning: editText = fmt ("%.1f", param (kTuning)); break;
        default: break;
    }
    keyboardWanted.store (true);
    command ({ UiCommand::Focus, 0, 0.0 });
}

void Editor::commitEditing (bool apply)
{
    if (editing == Field::None) return;
    if (apply && ! editText.empty())
    {
        char* end = nullptr;
        const double v = std::strtod (editText.c_str(), &end);
        if (end != editText.c_str() && std::isfinite (v))
        {
            if (editing == Field::Gain) edit (kGain, v);
            else if (editing == Field::Decay) edit (kDecay, v * 0.01);
            else if (editing == Field::Tuning) edit (kTuning, v);
        }
    }
    editing = Field::None;
    editText.clear();
    keyboardWanted.store (false);
    command ({ UiCommand::Unfocus, 0, 0.0 });
}

void Editor::handleKey (const InputEvent& e)
{
    if (editing == Field::None) return;
    if (e.type == InputEvent::Char)
    {
        char c = (char) (e.codepoint < 128 ? e.codepoint : 0);
        if (c == ',') c = '.';
        const bool ok = (c >= '0' && c <= '9') || c == '.' || (c == '-' && editing == Field::Gain);
        if (! ok) return;
        if (editSelectAll) { editText.clear(); editSelectAll = false; }
        if (editText.size() < 10) editText.push_back (c);
        return;
    }
    switch (e.key)
    {
        case Key::Enter:     commitEditing (true); break;
        case Key::Escape:    commitEditing (false); break;
        case Key::Tab:       commitEditing (true); break;
        case Key::Backspace:
            if (editSelectAll) { editText.clear(); editSelectAll = false; }
            else if (! editText.empty()) editText.pop_back();
            break;
        case Key::Delete:    editText.clear(); editSelectAll = false; break;
        case Key::Left: case Key::Right: editSelectAll = false; break;
        default: break;
    }
}

void Editor::handle (const InputEvent& e)
{
    needsDraw = true;
    if (e.type == InputEvent::Char || e.type == InputEvent::KeyDown) { handleKey (e); return; }

    const float s = L.s;
    mouseX = e.x;
    mouseY = e.y;
    mouseInside = e.type != InputEvent::Leave;

    auto knobHit = [&] { const float dx = e.x - L.knobX, dy = e.y - L.knobY; return dx * dx + dy * dy <= (L.knobR + 5 * s) * (L.knobR + 5 * s); };
    const bool inPopover = popoverOpen && L.popover.contains (e.x, e.y);
    const bool onDecay = inPopover && std::abs (e.y - L.decayTrack.cy()) < 11 * s && e.x > L.decayTrack.x - 9 * s && e.x < L.decayTrack.right() + 9 * s;

    if (e.type == InputEvent::Down)
    {
        if (editing != Field::None)
        {
            if (fieldRect (editing).contains (e.x, e.y)) return;   // click inside the field keeps editing
            commitEditing (true);
        }
        if (popoverOpen && ! inPopover && ! L.settingsBtn.contains (e.x, e.y)) { popoverOpen = false; return; }

        if (inPopover)
        {
            if (L.segColour.contains (e.x, e.y))     edit (kColourMode, e.x < L.segColour.cx() ? 0.0 : 1.0);
            else if (L.segBands.contains (e.x, e.y)) edit (kBandStyle, e.x < L.segBands.cx() ? 0.0 : 1.0);
            else if (L.segTheme.contains (e.x, e.y)) edit (kTheme, e.x < L.segTheme.cx() ? 0.0 : 1.0);
            else if (L.decayValue.contains (e.x, e.y))
            {
                if (e.doubleClick) startEditing (Field::Decay);
                else if (e.ctrl) edit (kDecay, kParams[kDecay].def);
            }
            else if (onDecay)
            {
                if (e.ctrl) { edit (kDecay, kParams[kDecay].def); return; }
                if (e.doubleClick) { startEditing (Field::Decay); return; }
                drag = Drag::Decay;
                beginEdit (kDecay);
                performEdit (kDecay, std::clamp ((e.x - L.decayTrack.x) / L.decayTrack.w, 0.0f, 1.0f) * 0.98);
            }
            else if (L.tuneMinus.contains (e.x, e.y)) edit (kTuning, param (kTuning) - (e.shift ? 0.1 : 0.5));
            else if (L.tunePlus.contains (e.x, e.y))  edit (kTuning, param (kTuning) + (e.shift ? 0.1 : 0.5));
            else if (L.tuneValue.contains (e.x, e.y))
            {
                if (e.ctrl) { edit (kTuning, 440.0); return; }
                if (e.doubleClick) { startEditing (Field::Tuning); return; }
                drag = Drag::Tuning;
                dragStartX = e.x;
                dragStartValue = param (kTuning);
                beginEdit (kTuning);
            }
            return;
        }
        if (knobHit())
        {
            if (e.ctrl) { edit (kGain, kParams[kGain].def); return; }
            if (e.doubleClick) { startEditing (Field::Gain); return; }
            drag = Drag::Knob;
            dragStartX = e.x;
            dragStartY = e.y;
            dragStartValue = core.params.getNorm (kGain);
            beginEdit (kGain);
            return;
        }
        if (L.freezeBtn.contains (e.x, e.y))   { edit (kFreeze, param (kFreeze) > 0.5f ? 0.0 : 1.0); return; }
        if (L.settingsBtn.contains (e.x, e.y)) { popoverOpen = ! popoverOpen; return; }
        if (L.grip.contains (e.x, e.y))
        {
            drag = Drag::Grip;
            dragStartX = e.x;
            dragStartY = e.y;
            dragStartW = curW;
        }
        return;
    }

    if (e.type == InputEvent::Move)
    {
        switch (drag)
        {
            case Drag::Knob:
            {
                const float px = (dragStartY - e.y) + (e.x - dragStartX) * 0.5f;
                performEdit (kGain, toPlain (kGain, std::clamp (dragStartValue + px / (220.0f * s) * (e.shift ? 0.1 : 1.0), 0.0, 1.0)));
                break;
            }
            case Drag::Decay:
                performEdit (kDecay, std::clamp ((e.x - L.decayTrack.x) / L.decayTrack.w, 0.0f, 1.0f) * 0.98);
                break;
            case Drag::Tuning:
                performEdit (kTuning, dragStartValue + (e.x - dragStartX) / s * (e.shift ? 0.01 : 0.1));
                break;
            case Drag::Grip:
            {
                const float dx = e.x - dragStartX, dy = (e.y - dragStartY) * (float) baseW / (float) baseH;
                int w = (int) std::lround ((float) dragStartW + std::max (dx, dy) * (float) dragStartW / L.W);
                int h = (int) std::lround ((float) w * (float) baseH / (float) baseW);
                constrain (w, h);
                if (std::abs (w - curW) >= 2)
                    command ({ UiCommand::Resize, 0, 0.0, w, h });
                break;
            }
            case Drag::None: break;
        }
    }
    else if (e.type == InputEvent::Up)
    {
        if (drag == Drag::Knob) endEdit (kGain);
        else if (drag == Drag::Decay) endEdit (kDecay);
        else if (drag == Drag::Tuning) endEdit (kTuning);
        else if (drag == Drag::Grip) command ({ UiCommand::SavePrefs, 0, 0.0 });
        drag = Drag::None;
    }
    else if (e.type == InputEvent::Wheel)
    {
        if (knobHit())
            edit (kGain, toPlain (kGain, std::clamp (core.params.getNorm (kGain) + e.wheel * (e.shift ? 0.005 : 0.03), 0.0, 1.0)));
        else if (onDecay || (inPopover && L.decayValue.contains (e.x, e.y)))
            edit (kDecay, param (kDecay) + e.wheel * 0.02);
        else if (inPopover && L.tuneValue.contains (e.x, e.y))
            edit (kTuning, param (kTuning) + e.wheel * (e.shift ? 0.1 : 0.5));
    }

    Cursor c = Cursor::Arrow;
    if (drag == Drag::Grip || L.grip.contains (e.x, e.y)) c = Cursor::ResizeNWSE;
    else if (drag != Drag::None) c = Cursor::Grab;
    else if (editing != Field::None && fieldRect (editing).contains (e.x, e.y)) c = Cursor::Text;
    else if (knobHit() || L.freezeBtn.contains (e.x, e.y) || L.settingsBtn.contains (e.x, e.y) || inPopover) c = Cursor::Hand;
    cursorState.store ((int) c, std::memory_order_relaxed);

    if (mouseInside && ! inPopover && drag == Drag::None && inDisc (e.x, e.y))
        hoverPitch = spiral::pitchAt ((e.x - (L.cx - L.R)) / (2 * L.R), (e.y - (L.cy - L.R)) / (2 * L.R), param (kTuning));
    else
        hoverPitch = {};
}

bool Editor::frame (double now)
{
    if (! glReady) return false;

    const int w = reqW.load(), h = reqH.load();
    const float sc = reqScale.load();
    if (w != curW || h != curH || std::abs (sc - curScale) > 0.001f)
    {
        curW = w; curH = h; curScale = sc;
        computeLayout();
        lastResize = now;
        staticDirty = needsDraw = true;
    }
    // Re-bake fonts for the exact zoom once resizing settles (crisp text at any size).
    if (std::abs (r.bakedUiScale() - L.s) > 0.001f || std::abs (r.scale() - curScale) > 0.001f)
    {
        if (r.bakedUiScale() == 0.0f || now - lastResize > 0.15)
        {
            r.setScale (curScale, L.s);
            staticDirty = needsDraw = true;
        }
    }

    for (;;)
    {
        InputEvent e;
        {
            std::lock_guard<std::mutex> g (queueLock);
            if (events.empty()) break;
            e = events.front();
            events.pop_front();
        }
        handle (e);
    }

    const uint32_t pv = core.params.getVersion();
    if (pv != lastParamVersion) { lastParamVersion = pv; needsDraw = true; }
    const int th = param (kTheme) > 0.5f ? 1 : 0;
    if (th != curTheme) { curTheme = th; staticDirty = true; }

    if (now - lastAnalysis >= 1.0 / 61.0)
    {
        lastAnalysis = now;
        analyzer.configure (core.getSampleRate());
        Analyzer::Settings st;
        st.gain = param (kGain);
        st.colourMode = (int) param (kColourMode);
        st.decay = param (kDecay);
        st.freeze = param (kFreeze) > 0.5f;
        st.a4 = param (kTuning);
        if (analyzer.update (core.tap, st))
        {
            spiral.upload (analyzer.colours(), analyzer.fftSize());
            needsDraw = true;
        }
    }
    if (now - lastPeakUpdate > 0.12)   // steady, readable peak readout
    {
        lastPeakUpdate = now;
        const auto p = spiral::pitchFromFrequency (analyzer.peakFrequency(), param (kTuning));
        if (p.valid != peakPitch.valid || p.noteIndex != peakPitch.noteIndex || p.octave != peakPitch.octave || p.cents != peakPitch.cents)
        { peakPitch = p; needsDraw = true; }
    }

    const float dt = (float) std::clamp (now - animTime, 0.0, 0.1);
    animTime = now;
    auto anim = [&] (float& v, float target, float speed)
    {
        const float nv = approach (v, target, dt, speed);
        if (std::abs (nv - target) < 0.002f) { if (v != target) needsDraw = true; v = target; }
        else { v = nv; needsDraw = true; }
    };
    const float s = L.s;
    const float kdx = mouseX - L.knobX, kdy = mouseY - L.knobY;
    anim (popoverAnim, popoverOpen ? 1.0f : 0.0f, 20.0f);
    anim (hoverKnob, (drag == Drag::Knob || (mouseInside && kdx * kdx + kdy * kdy < (L.knobR + 5 * s) * (L.knobR + 5 * s))) ? 1.0f : 0.0f, 14.0f);
    anim (hoverFreeze, mouseInside && L.freezeBtn.contains (mouseX, mouseY) ? 1.0f : 0.0f, 14.0f);
    anim (hoverSettings, mouseInside && L.settingsBtn.contains (mouseX, mouseY) ? 1.0f : 0.0f, 14.0f);
    if (editing != Field::None && std::fmod (now, 1.0) < 0.05) needsDraw = true;   // caret blink

    if (! needsDraw && ! staticDirty) return false;
    needsDraw = false;
    draw (now);
    return true;
}

// ======================================================================================
// Drawing
// ======================================================================================
void Editor::draw (double now)
{
    const int fbW = (int) std::lround (curW * curScale), fbH = (int) std::lround (curH * curScale);
    const Theme& T = theme();
    gl::f.BindFramebuffer (gl::FRAMEBUFFER, 0);
    gl::f.Viewport (0, 0, fbW, fbH);
    gl::f.Disable (gl::DEPTH_TEST);
    gl::f.Disable (gl::CULL_FACE);
    r.begin (fbW, fbH);

    // Static parts are rendered once into cached layers (only on resize / theme change).
    if (staticDirty)
    {
        if (r.beginLayer (backLayer)) { drawBackLayer(); r.endLayer(); }
        if (r.beginLayer (frontLayer)) { drawFrontLayer(); r.endLayer(); }
        staticDirty = false;
    }

    gl::f.ClearColor (T.bgBottom.r, T.bgBottom.g, T.bgBottom.b, 1.0f);
    gl::f.Clear (gl::COLOR_BUFFER_BIT);
    r.drawLayer (backLayer);

    SpiralPass::Params sp;
    sp.x = (L.cx - L.R) * curScale;
    sp.y = (L.cy - L.R) * curScale;
    sp.size = 2 * L.R * curScale;
    sp.fbHeight = fbH;
    sp.fftSize = analyzer.fftSize();
    sp.sampleRate = analyzer.sampleRate();
    sp.c0 = spiral::c0For (param (kTuning));
    sp.bandStyle = (int) param (kBandStyle);
    sp.edgePx = std::max (1.0f, curScale);
    spiral.draw (sp);
    gl::f.Viewport (0, 0, fbW, fbH);

    r.drawLayer (frontLayer);
    drawNotes();
    drawReadouts();
    drawKnob();
    drawToolbar();
    if (popoverAnim > 0.01f) drawPopover();
    drawEditField (now);

    const float s = L.s;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j <= i; ++j)
            r.circle (L.grip.right() - 2.5f * s - (float) j * 4.0f * s, L.grip.bottom() - 2.5f * s - (float) (i - j) * 4.0f * s,
                      1.0f * s, Paint (T.ink3.withAlpha (0.8f)));
    r.flush();
}

void Editor::drawBackLayer()
{
    const Theme& T = theme();
    const float s = L.s, R = L.R, bw = L.bezel;
    r.rect ({ 0, 0, L.W, L.H }, 0, Paint (T.bgTop, T.bgBottom));
    r.rect ({ 0, 0, L.W, 1.0f * s }, 0, Paint (T.sheen));
    drawLogo();

    // Bezel: soft shadow, machined rim, inner lip.
    r.circleShadow (L.cx, L.cy + 9 * s, R + bw, 24 * s, black.withAlpha (std::min (1.0f, 0.36f * T.shadow)));
    r.ring (L.cx, L.cy, R + bw * 0.5f, bw + 1.0f, Paint (T.rimTop, T.rimBottom));
    r.ring (L.cx, L.cy, R + bw * 0.6f, bw * 0.55f, Paint (Color::hex (0x2A2D32), Color::hex (0x040405)));
    r.ring (L.cx, L.cy, R + bw - 0.6f * s, 1.3f * s, Paint (T.rimLip, T.rimLip.withAlpha (0.0f)));

    // Knob card (static part).
    const Rect c = L.knobCard;
    r.shadow (c.offset (0, 6 * s), 13 * s, 16 * s, black.withAlpha (std::min (1.0f, 0.24f * T.shadow)));
    r.rect (c, 13 * s, Paint (T.card, T.cardBottom));
    r.rectStroke (c, 13 * s, 1.0f, Paint (T.cardStroke));
    r.textIn ("VISUALISATION", { c.x, c.y + 8 * s, c.w, 14 * s }, 7.5f * s, FontWeight::SemiBold, T.ink3, Align::Centre, 0.9f * s);
    r.textIn ("COLOUR GAIN", { c.x, c.bottom() - 21 * s, c.w, 14 * s }, 7.5f * s, FontWeight::SemiBold, T.ink2, Align::Centre, 0.9f * s);
}

void Editor::drawFrontLayer()
{
    const float s = L.s, R = L.R, cx = L.cx, cy = L.cy;
    r.vignette (cx, cy, R * 0.80f, R + 1.0f, black.withAlpha (0.93f));
    for (int k = 0; k < 12; ++k)
    {
        const float a = TWO_PI * (float) k / 12.0f, sa = std::sin (a), ca = -std::cos (a);
        r.line (cx + sa * R * 0.06f, cy + ca * R * 0.06f, cx + sa * R * 0.86f, cy + ca * R * 0.86f, 0.9f * s, white.withAlpha (0.075f));
    }
    r.circle (cx, cy, 4.0f * s, Paint (Color::hex (0x0A0A0B)));
    r.ring (cx, cy, 4.0f * s, 1.0f * s, Paint (white.withAlpha (0.14f)));
    r.ring (cx, cy, R + 0.5f, 2.0f * s, Paint (black.withAlpha (0.9f)));
    r.ring (cx, cy, R + 2.0f * s, 1.0f * s, Paint (white.withAlpha (0.10f), white.withAlpha (0.0f)));
}

void Editor::drawLogo()
{
    const Theme& T = theme();
    const float s = L.s;
    // Mark: three spiral turns in the analyser's own colours (bass red -> mids green -> highs blue).
    const float mx = 31 * s, my = 29 * s;
    r.circle (mx, my, 13 * s, Paint (Color::hex (0x111214), Color::hex (0x2A2D33)));
    r.ring (mx, my, 4.0f * s, 2.0f * s, Paint (Color::hex (0xFF5A3C), Color::hex (0xFF9A2F), 1, 0), 0.0f, 4.6f);
    r.ring (mx, my, 7.2f * s, 2.0f * s, Paint (Color::hex (0xF6D23A), Color::hex (0x44C767), 1, 0), 0.9f, 5.9f);
    r.ring (mx, my, 10.4f * s, 2.0f * s, Paint (Color::hex (0x2FB8A6), Color::hex (0x4A6CFF), 1, 0), 1.8f, 6.9f);

    r.text ("MODERN", 51 * s, 23 * s, 8.0f * s, FontWeight::Black, T.ink3, Align::Left, 2.4f * s);
    r.text ("SPIRAL", 50 * s, 42.5f * s, 21.0f * s, FontWeight::Black, T.ink, Align::Left, -0.3f * s);
}

void Editor::drawReadouts()
{
    const Theme& T = theme();
    const float s = L.s;

    // Top-right: strongest pitch (where the original had its badge).
    const float rx = L.W - 18 * s;
    r.text ("PEAK", rx, 22 * s, 7.5f * s, FontWeight::SemiBold, T.ink3, Align::Right, 1.6f * s);
    if (peakPitch.valid)
    {
        const std::string note = std::string (spiral::noteName (peakPitch.noteIndex)) + std::to_string (peakPitch.octave);
        r.text (note, rx, 43 * s, 18 * s, FontWeight::Bold, T.ink, Align::Right, -0.2f * s);
        const std::string ct = centsText (peakPitch.cents);
        const float cw = r.textWidth (ct, 9.5f * s, FontWeight::SemiBold);
        r.text (ct, rx, 57 * s, 9.5f * s, FontWeight::SemiBold, std::abs (peakPitch.cents) <= 5 ? good : T.ink2, Align::Right);
        r.text (hzText (peakPitch.frequency), rx - cw - 7 * s, 57 * s, 9.5f * s, FontWeight::SemiBold, T.ink2, Align::Right);
    }
    else
    {
        r.text ("-", rx, 43 * s, 18 * s, FontWeight::Bold, T.ink3, Align::Right);
    }

    // Bottom-left: pitch under the cursor (the original's readout corner) + marker on the disc.
    if (hoverPitch.valid && mouseInside)
    {
        const float lx = 18 * s, by = L.freezeBtn.y - 10 * s;
        r.text ("CURSOR", lx, by - 36 * s, 7.5f * s, FontWeight::SemiBold, T.ink3, Align::Left, 1.6f * s);
        const std::string note = std::string (spiral::noteName (hoverPitch.noteIndex)) + std::to_string (hoverPitch.octave);
        r.text (note, lx - 0.5f * s, by - 15 * s, 18 * s, FontWeight::Bold, T.ink, Align::Left, -0.2f * s);
        const std::string hz = hzText (hoverPitch.frequency);
        const float hw = r.textWidth (hz, 9.5f * s, FontWeight::SemiBold);
        r.text (hz, lx, by - 1 * s, 9.5f * s, FontWeight::SemiBold, T.ink2, Align::Left);
        r.text (centsText (hoverPitch.cents), lx + hw + 7 * s, by - 1 * s, 9.5f * s, FontWeight::SemiBold,
                std::abs (hoverPitch.cents) <= 5 ? good : T.ink2, Align::Left);

        r.ring (mouseX, mouseY, 6.5f * s, 1.5f * s, Paint (white.withAlpha (0.95f)));
        r.ring (mouseX, mouseY, 8.0f * s, 1.1f * s, Paint (black.withAlpha (0.5f)));
    }
}

void Editor::drawNotes()
{
    const float s = L.s, R = L.R, cx = L.cx, cy = L.cy;
    const auto& chroma = analyzer.chroma();
    for (int k = 0; k < 12; ++k)
    {
        const float a = TWO_PI * (float) k / 12.0f;
        const float x = cx + std::sin (a) * R * 0.93f, y = cy - std::cos (a) * R * 0.93f;
        const float e = std::clamp (chroma[(size_t) k], 0.0f, 1.0f);
        if (e > 0.02f)
            r.circle (x, y, 13 * s, Paint::radial (accent.withAlpha (0.55f * e), accent.withAlpha (0.0f)));
        r.textIn (spiral::noteName (k), { x - 18 * s, y - 9 * s, 36 * s, 18 * s }, 12.5f * s, FontWeight::SemiBold,
                  white.withAlpha (0.52f + 0.48f * e), Align::Centre);
    }
}

void Editor::drawKnob()
{
    const Theme& T = theme();
    const float s = L.s, x = L.knobX, y = L.knobY, R = L.knobR;
    const float n = (float) core.params.getNorm (kGain);
    const float a1 = knobA0 + n * knobSweep;
    const float rr = R - 3.5f * s;

    r.ring (x, y, rr, 5.5f * s, Paint (T.trackStrong), knobA0, knobA0 + knobSweep);
    if (n > 0.001f)
    {
        r.ring (x, y, rr, 11 * s, Paint (accent.withAlpha (0.10f + 0.12f * hoverKnob)), knobA0, a1);
        r.ring (x, y, rr, 5.5f * s, Paint (accentHi, accent, 1, 1), knobA0, a1);
    }
    const float bodyR = R - 9.5f * s;
    r.circleShadow (x, y + 2.5f * s, bodyR, 5 * s, black.withAlpha (0.45f));
    r.circle (x, y, bodyR, Paint (Color::hex (0x4A4E56), Color::hex (0x131417)));
    r.ring (x, y, bodyR - 0.5f * s, 1.0f * s, Paint (white.withAlpha (0.24f + 0.12f * hoverKnob), white.withAlpha (0.0f)));
    r.circle (x + std::sin (a1) * (bodyR - 4.5f * s), y - std::cos (a1) * (bodyR - 4.5f * s), 1.8f * s, Paint (accentHi));

    if (editing != Field::Gain)
    {
        const double g = param (kGain);
        r.textIn (g < 10.0 ? fmt ("%.1f", g) : fmt ("%.0f", g), { x - bodyR, y - bodyR, 2 * bodyR, 2 * bodyR },
                  10.5f * s, FontWeight::Bold, white.withAlpha (0.95f), Align::Centre);
    }

    if (drag == Drag::Knob)
    {
        const std::string t = fmt ("%.2f x", param (kGain));
        const float tw = r.textWidth (t, 10.5f * s, FontWeight::SemiBold) + 16 * s;
        const Rect tip { std::min (x - tw * 0.5f, L.W - 8 * s - tw), L.knobCard.y - 28 * s, tw, 21 * s };
        r.shadow (tip.offset (0, 2 * s), 10 * s, 7 * s, black.withAlpha (0.3f));
        r.rect (tip, 10.5f * s, Paint (T.tip));
        r.textIn (t, tip, 10.5f * s, FontWeight::SemiBold, white, Align::Centre);
    }
}

void Editor::drawToolbar()
{
    const Theme& T = theme();
    const float s = L.s;
    auto button = [&] (Rect b, bool on, float hover)
    {
        r.circleShadow (b.cx(), b.cy() + 2.5f * s, b.w * 0.5f, 6 * s, black.withAlpha (std::min (1.0f, (0.18f + 0.08f * hover) * T.shadow)));
        if (on) r.circle (b.cx(), b.cy(), b.w * 0.5f, Paint (accentHi, accent));
        else    r.circle (b.cx(), b.cy(), b.w * 0.5f, Paint (T.button, T.buttonBottom));
        r.ring (b.cx(), b.cy(), b.w * 0.5f - 0.5f, 1.0f, Paint (T.cardStroke));
    };

    const bool frozen = param (kFreeze) > 0.5f;
    button (L.freezeBtn, frozen, hoverFreeze);
    {
        const float cx = L.freezeBtn.cx(), cy = L.freezeBtn.cy(), len = 7 * s;
        const Color ic = frozen ? white : T.ink2;
        for (int i = 0; i < 3; ++i)
        {
            const float a = PI / 3.0f * (float) i, dx = std::sin (a) * len, dy = -std::cos (a) * len;
            r.line (cx - dx, cy - dy, cx + dx, cy + dy, 1.4f * s, ic);
            for (int sg = -1; sg <= 1; sg += 2)
            {
                const float tx = cx + dx * 0.6f * (float) sg, ty = cy + dy * 0.6f * (float) sg, b1 = a + (sg > 0 ? 0.0f : PI);
                r.line (tx, ty, tx + std::sin (b1 + 0.7f) * 2.6f * s, ty - std::cos (b1 + 0.7f) * 2.6f * s, 1.2f * s, ic);
                r.line (tx, ty, tx + std::sin (b1 - 0.7f) * 2.6f * s, ty - std::cos (b1 - 0.7f) * 2.6f * s, 1.2f * s, ic);
            }
        }
    }

    button (L.settingsBtn, popoverOpen, hoverSettings);
    {
        const float cx = L.settingsBtn.cx(), cy = L.settingsBtn.cy();
        const Color ic = popoverOpen ? white : T.ink2;
        const float kx[3] = { -2.8f, 2.8f, -0.8f };
        for (int i = 0; i < 3; ++i)
        {
            const float yy = cy + (float) (i - 1) * 4.3f * s;
            r.line (cx - 6.5f * s, yy, cx + 6.5f * s, yy, 1.3f * s, ic);
            r.circle (cx + kx[i] * s, yy, 2.1f * s, Paint (ic));
        }
    }
}

void Editor::drawSegmented (Rect b, const char* a, const char* c, int selected, float al)
{
    const Theme& T = theme();
    const float s = L.s;
    r.rect (b, 8 * s, Paint (T.track.withAlpha (al)));
    const Rect pill { b.x + 2.5f * s + (selected ? b.w * 0.5f : 0.0f), b.y + 2.5f * s, b.w * 0.5f - 5 * s, b.h - 5 * s };
    r.shadow (pill.offset (0, 1 * s), 6 * s, 3 * s, black.withAlpha (0.16f * al * T.shadow));
    r.rect (pill, 6 * s, Paint (T.field.withAlpha (al)));
    r.textIn (a, { b.x, b.y, b.w * 0.5f, b.h }, 10.5f * s, FontWeight::SemiBold, (selected == 0 ? T.ink : T.ink2).withAlpha (al), Align::Centre);
    r.textIn (c, { b.cx(), b.y, b.w * 0.5f, b.h }, 10.5f * s, FontWeight::SemiBold, (selected == 1 ? T.ink : T.ink2).withAlpha (al), Align::Centre);
}

void Editor::drawPopover()
{
    const Theme& T = theme();
    const float s = L.s, t = popoverAnim, dy = (1.0f - t) * 8 * s;
    const Rect p = L.popover.offset (0, dy);

    r.shadow (p.offset (0, 9 * s), 16 * s, 24 * s, black.withAlpha (std::min (1.0f, 0.28f * T.shadow) * t));
    r.rect (p, 16 * s, Paint (T.card.withAlpha (t), T.cardBottom.withAlpha (t)));
    r.rectStroke (p, 16 * s, 1.0f, Paint (T.cardStroke.withAlpha (T.cardStroke.a * t)));
    r.text ("DISPLAY", p.x + 18 * s, p.y + 25 * s, 7.5f * s, FontWeight::SemiBold, T.ink3.withAlpha (t), Align::Left, 1.8f * s);

    auto label = [&] (const char* txt, Rect row) { r.textIn (txt, { p.x + 18 * s, row.y + dy, 86 * s, row.h }, 10.5f * s, FontWeight::SemiBold, T.ink2.withAlpha (t), Align::Left); };
    label ("Colours", L.segColour);
    label ("Bands", L.segBands);
    label ("Theme", L.segTheme);
    label ("Persistence", { 0, L.decayTrack.cy() - 11 * s, 0, 22 * s });
    label ("A4 tuning", L.tuneValue);

    drawSegmented (L.segColour.offset (0, dy), "Frequency", "Stereo", (int) param (kColourMode), t);
    drawSegmented (L.segBands.offset (0, dy), "Smooth", "Sharp", (int) param (kBandStyle), t);
    drawSegmented (L.segTheme.offset (0, dy), "Light", "Dark", (int) param (kTheme), t);

    const Rect tr = L.decayTrack.offset (0, dy);
    const float v = param (kDecay) / 0.98f, tx = tr.x + tr.w * v;
    r.rect (tr, tr.h * 0.5f, Paint (T.trackStrong.withAlpha (t)));
    r.rect ({ tr.x, tr.y, tr.w * v, tr.h }, tr.h * 0.5f, Paint (accentHi.withAlpha (t), accent.withAlpha (t), 1, 0));
    r.circleShadow (tx, tr.cy() + 1.5f * s, 7 * s, 3.5f * s, black.withAlpha (0.25f * t));
    r.circle (tx, tr.cy(), 7 * s, Paint (white.withAlpha (t)));
    r.ring (tx, tr.cy(), 6.5f * s, 1.5f * s, Paint (accent.withAlpha (t)));
    if (editing != Field::Decay)
        r.textIn (fmt ("%.0f%%", param (kDecay) * 100.0), L.decayValue.offset (0, dy), 10.5f * s, FontWeight::SemiBold, T.ink.withAlpha (t), Align::Right);

    auto stepBtn = [&] (Rect b, bool plus)
    {
        b = b.offset (0, dy);
        r.rect (b, 7 * s, Paint (T.track.withAlpha (t)));
        r.line (b.cx() - 4.5f * s, b.cy(), b.cx() + 4.5f * s, b.cy(), 1.6f * s, T.ink2.withAlpha (t));
        if (plus) r.line (b.cx(), b.cy() - 4.5f * s, b.cx(), b.cy() + 4.5f * s, 1.6f * s, T.ink2.withAlpha (t));
    };
    stepBtn (L.tuneMinus, false);
    stepBtn (L.tunePlus, true);
    if (editing != Field::Tuning)
    {
        const Rect tv = L.tuneValue.offset (0, dy);
        r.rect (tv, 7 * s, Paint (T.field.withAlpha (t)));
        r.rectStroke (tv, 7 * s, 1.0f, Paint (T.cardStroke.withAlpha (T.cardStroke.a * t)));
        r.textIn (fmt ("%.1f Hz", param (kTuning)), tv, 10.5f * s, FontWeight::SemiBold, T.ink.withAlpha (t), Align::Centre);
    }
}

void Editor::drawEditField (double now)
{
    if (editing == Field::None) return;
    if ((editing == Field::Decay || editing == Field::Tuning) && popoverAnim < 0.99f) return;
    const Theme& T = theme();
    const float s = L.s;
    const Rect f = fieldRect (editing);
    r.shadow (f.offset (0, 2 * s), 7 * s, 6 * s, black.withAlpha (0.25f * T.shadow));
    r.rect (f, 7 * s, Paint (T.field));
    r.rectStroke (f, 7 * s, 1.5f * s, Paint (accent));

    const char* unit = editing == Field::Gain ? " x" : (editing == Field::Decay ? " %" : " Hz");
    const float size = 10.5f * s;
    const float tw = r.textWidth (editText, size, FontWeight::Bold), uw = r.textWidth (unit, size, FontWeight::SemiBold);
    const float x0 = f.cx() - (tw + uw) * 0.5f;
    if (editSelectAll && ! editText.empty())
        r.rect ({ x0 - 2 * s, f.cy() - 7.5f * s, tw + 4 * s, 15 * s }, 3 * s, Paint (accent.withAlpha (0.25f)));
    r.textIn (editText, { x0, f.y, tw, f.h }, size, FontWeight::Bold, T.ink, Align::Left);
    r.textIn (unit, { x0 + tw, f.y, uw, f.h }, size, FontWeight::SemiBold, T.ink3, Align::Left);
    if (std::fmod (now, 1.0) < 0.55)
        r.rect ({ x0 + tw + 0.5f * s, f.cy() - 6.5f * s, 1.3f * s, 13 * s }, 0.6f * s, Paint (accent));
}
} // namespace ms::ui
