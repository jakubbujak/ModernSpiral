#include "Editor.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace ms::ui
{
namespace
{
constexpr float PI = 3.14159265358979f;
constexpr float TWO_PI = 6.28318530718f;
constexpr float knobA0 = 1.25f * PI, knobSweep = 1.5f * PI;   // 7 o'clock .. 5 o'clock

// Palette: light anodised panel (like the original's grey) with modern ink and an orange accent.
const Color bgTop     = Color::hex (0xF4F5F7);
const Color bgBottom  = Color::hex (0xD5D8DD);
const Color ink       = Color::hex (0x15171B);
const Color ink2      = Color::hex (0x5A616B);
const Color ink3      = Color::hex (0x959CA6);
const Color accent    = Color::hex (0xFF7417);
const Color accentHi  = Color::hex (0xFFB03A);
const Color cardFill  = Color::hex (0xFCFCFD);
const Color trackFill = Color::hex (0xE9EBEF);
const Color black     = Color::hex (0x000000);
const Color white     = Color::hex (0xFFFFFF);

float approach (float v, float target, float dt, float speed)
{
    const float k = 1.0f - std::exp (-dt * speed);
    return v + (target - v) * k;
}

std::string fmt (const char* f, double v)
{
    char b[64];
    std::snprintf (b, sizeof b, f, v);
    return b;
}
} // namespace

Editor::Editor (SpiralCore& c) : core (c) {}

// ======================================================================================
// UI thread side
// ======================================================================================
void Editor::constrain (int& w, int& h) noexcept
{
    const float sw = (float) w / (float) baseW, sh = (float) h / (float) baseH;
    float s = std::min (sw, sh);
    if (s <= 0.0f || ! std::isfinite (s)) s = 1.0f;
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
        events.back() = e;   // coalesce mouse moves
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

void Editor::beginEdit (uint32_t id)                { command ({ UiCommand::BeginEdit, id, 0.0 }); }
void Editor::endEdit (uint32_t id)                  { command ({ UiCommand::EndEdit, id, 0.0 }); }
void Editor::performEdit (uint32_t id, double plain)
{
    plain = clampPlain (id, plain);
    core.params.set (id, plain);                     // visuals react immediately
    command ({ UiCommand::PerformEdit, id, plain });
}
void Editor::edit (uint32_t id, double plain) { beginEdit (id); performEdit (id, plain); endEdit (id); }

// ======================================================================================
// Render thread side
// ======================================================================================
bool Editor::initGL()
{
    glReady = r.init() && spiral.init();
    curScale = 0.0f;
    needsDraw = true;
    return glReady;
}

void Editor::shutdownGL()
{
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

    const float D = 540.0f * s;
    L.R = D * 0.5f;
    L.cx = L.W * 0.5f;
    L.cy = 86.0f * s + L.R;
    L.bezel = 20.0f * s;

    L.readout = { L.W - 24 * s - 232 * s, 22 * s, 232 * s, 36 * s };
    L.knobCard = { L.W - 144 * s, L.H - 156 * s, 126 * s, 138 * s };
    L.knobX = L.knobCard.cx();
    L.knobY = L.knobCard.y + 72 * s;
    L.knobR = 34 * s;

    const float b = 40 * s;
    L.freezeBtn = { 22 * s, L.H - 22 * s - b, b, b };
    L.settingsBtn = { 22 * s + b + 10 * s, L.H - 22 * s - b, b, b };
    L.popover = { 18 * s, L.H - 22 * s - b - 14 * s - 214 * s, 312 * s, 214 * s };

    const Rect& p = L.popover;
    const float cx0 = p.x + 112 * s, cw = p.w - 112 * s - 18 * s;
    L.segColour  = { cx0, p.y + 52 * s, cw, 30 * s };
    L.segBands   = { cx0, p.y + 92 * s, cw, 30 * s };
    L.decayTrack = { cx0 + 8 * s, p.y + 147 * s, cw - 16 * s - 44 * s, 4 * s };
    L.tuneMinus  = { cx0, p.y + 170 * s, 30 * s, 28 * s };
    L.tunePlus   = { cx0 + cw - 30 * s, p.y + 170 * s, 30 * s, 28 * s };
    L.tuneValue  = { cx0 + 34 * s, p.y + 170 * s, cw - 68 * s, 28 * s };
    L.grip = { L.W - 20 * s, L.H - 20 * s, 18 * s, 18 * s };
}

bool Editor::inDisc (float x, float y) const
{
    const float dx = x - L.cx, dy = y - L.cy;
    return dx * dx + dy * dy <= L.R * L.R;
}

void Editor::handle (const InputEvent& e, double now)
{
    (void) now;
    const float s = L.s;
    mouseX = e.x;
    mouseY = e.y;
    mouseInside = e.type != InputEvent::Leave;
    needsDraw = true;

    auto knobHit = [&] { const float dx = e.x - L.knobX, dy = e.y - L.knobY; return dx * dx + dy * dy <= (L.knobR + 6 * s) * (L.knobR + 6 * s); };
    const bool popVisible = popoverOpen;
    const bool inPopover = popVisible && L.popover.contains (e.x, e.y);

    switch (e.type)
    {
        case InputEvent::Down:
        {
            if (popVisible && ! inPopover && ! L.settingsBtn.contains (e.x, e.y))
            {
                popoverOpen = false;   // click outside closes
                return;
            }
            if (inPopover)
            {
                if (L.segColour.contains (e.x, e.y))
                    edit (kColourMode, e.x < L.segColour.cx() ? 0.0 : 1.0);
                else if (L.segBands.contains (e.x, e.y))
                    edit (kBandStyle, e.x < L.segBands.cx() ? 0.0 : 1.0);
                else if (std::abs (e.y - L.decayTrack.cy()) < 12 * s && e.x > L.decayTrack.x - 10 * s && e.x < L.decayTrack.right() + 10 * s)
                {
                    if (e.doubleClick) { edit (kDecay, 0.0); return; }
                    drag = Drag::Decay;
                    beginEdit (kDecay);
                    performEdit (kDecay, std::clamp ((e.x - L.decayTrack.x) / L.decayTrack.w, 0.0f, 1.0f) * 0.98);
                }
                else if (L.tuneMinus.contains (e.x, e.y))
                    edit (kTuning, param (kTuning) - (e.shift ? 0.1 : 0.5));
                else if (L.tunePlus.contains (e.x, e.y))
                    edit (kTuning, param (kTuning) + (e.shift ? 0.1 : 0.5));
                else if (L.tuneValue.contains (e.x, e.y))
                {
                    if (e.doubleClick) { edit (kTuning, 440.0); return; }
                    drag = Drag::Tuning;
                    dragStartX = e.x;
                    dragStartValue = param (kTuning);
                    beginEdit (kTuning);
                }
                return;
            }
            if (knobHit())
            {
                if (e.doubleClick) { edit (kGain, kParams[kGain].def); return; }
                drag = Drag::Knob;
                dragStartX = e.x;
                dragStartY = e.y;
                dragStartValue = core.params.getNorm (kGain);
                beginEdit (kGain);
                return;
            }
            if (L.freezeBtn.contains (e.x, e.y)) { edit (kFreeze, param (kFreeze) > 0.5f ? 0.0 : 1.0); return; }
            if (L.settingsBtn.contains (e.x, e.y)) { popoverOpen = ! popoverOpen; return; }
            if (L.grip.contains (e.x, e.y))
            {
                drag = Drag::Grip;
                dragStartX = e.x;
                dragStartY = e.y;
                dragStartW = curW;
                return;
            }
            return;
        }

        case InputEvent::Move:
        {
            switch (drag)
            {
                case Drag::Knob:
                {
                    const float px = (dragStartY - e.y) + (e.x - dragStartX) * 0.5f;
                    const double n = std::clamp (dragStartValue + px / (240.0f * s) * (e.shift ? 0.1 : 1.0), 0.0, 1.0);
                    performEdit (kGain, toPlain (kGain, n));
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
                    // Resize from the corner (aspect ratio kept); the host confirms via setSize.
                    const float dx = e.x - dragStartX, dy = (e.y - dragStartY) * (float) baseW / (float) baseH;
                    int w = (int) std::lround ((float) dragStartW + std::max (dx, dy) * (float) dragStartW / L.W);
                    int h = 0;
                    h = (int) std::lround ((float) w * (float) baseH / (float) baseW);
                    constrain (w, h);
                    if (std::abs (w - curW) >= 2)
                        command ({ UiCommand::Resize, 0, 0.0, w, h });
                    break;
                }
                case Drag::None: break;
            }
            break;
        }

        case InputEvent::Up:
            switch (drag)
            {
                case Drag::Knob: endEdit (kGain); break;
                case Drag::Decay: endEdit (kDecay); break;
                case Drag::Tuning: endEdit (kTuning); break;
                default: break;
            }
            drag = Drag::None;
            break;

        case InputEvent::Wheel:
            if (knobHit())
                edit (kGain, toPlain (kGain, std::clamp (core.params.getNorm (kGain) + e.wheel * (e.shift ? 0.005 : 0.03), 0.0, 1.0)));
            else if (inPopover && L.tuneValue.contains (e.x, e.y))
                edit (kTuning, param (kTuning) + e.wheel * (e.shift ? 0.1 : 0.5));
            break;

        case InputEvent::Leave:
            break;
    }

    // Cursor + hover readout.
    Cursor c = Cursor::Arrow;
    if (drag == Drag::Grip || L.grip.contains (e.x, e.y)) c = Cursor::ResizeNWSE;
    else if (drag != Drag::None) c = Cursor::Grab;
    else if (knobHit() || L.freezeBtn.contains (e.x, e.y) || L.settingsBtn.contains (e.x, e.y)
             || (popVisible && inPopover)) c = Cursor::Hand;
    cursorState.store ((int) c, std::memory_order_relaxed);

    if (mouseInside && ! inPopover && inDisc (e.x, e.y) && drag == Drag::None)
        hoverPitch = spiral::pitchAt ((e.x - (L.cx - L.R)) / (2 * L.R), (e.y - (L.cy - L.R)) / (2 * L.R), param (kTuning));
    else
        hoverPitch = {};
}

bool Editor::frame (double now)
{
    if (! glReady)
        return false;

    // Size / scale changes from the UI thread.
    int w = reqW.load(), h = reqH.load();
    const float sc = reqScale.load();
    if (w != curW || h != curH || std::abs (sc - curScale) > 0.001f)
    {
        if (std::abs (sc - curScale) > 0.001f)
            r.setScale (sc);
        curW = w;
        curH = h;
        curScale = sc;
        computeLayout();
        needsDraw = true;
    }

    // Input.
    for (;;)
    {
        InputEvent e;
        {
            std::lock_guard<std::mutex> g (queueLock);
            if (events.empty()) break;
            e = events.front();
            events.pop_front();
        }
        handle (e, now);
    }

    const uint32_t pv = core.params.getVersion();
    if (pv != lastParamVersion) { lastParamVersion = pv; needsDraw = true; }

    // Analysis at up to 60 Hz.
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

    // Animations.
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
    anim (popoverAnim, popoverOpen ? 1.0f : 0.0f, 18.0f);
    anim (hoverKnob, (drag == Drag::Knob || (mouseInside && kdx * kdx + kdy * kdy < (L.knobR + 6 * s) * (L.knobR + 6 * s))) ? 1.0f : 0.0f, 14.0f);
    anim (hoverFreeze, mouseInside && L.freezeBtn.contains (mouseX, mouseY) ? 1.0f : 0.0f, 14.0f);
    anim (hoverSettings, mouseInside && L.settingsBtn.contains (mouseX, mouseY) ? 1.0f : 0.0f, 14.0f);

    if (! needsDraw)
        return false;
    needsDraw = false;
    lastDraw = now;
    draw (now);
    return true;
}

// ======================================================================================
// Drawing
// ======================================================================================
void Editor::draw (double)
{
    const int fbW = (int) std::lround (curW * curScale), fbH = (int) std::lround (curH * curScale);
    gl::f.Viewport (0, 0, fbW, fbH);
    gl::f.Disable (gl::DEPTH_TEST);
    gl::f.Disable (gl::CULL_FACE);
    gl::f.ClearColor (bgBottom.r, bgBottom.g, bgBottom.b, 1.0f);
    gl::f.Clear (gl::COLOR_BUFFER_BIT);

    r.begin (fbW, fbH);

    // Panel: soft vertical gradient with a faint top sheen.
    r.rect ({ 0, 0, L.W, L.H }, 0, Paint (bgTop, bgBottom));
    r.rect ({ 0, 0, L.W, 1.0f * L.s }, 0, Paint (white.withAlpha (0.9f)));

    drawHeader();

    // Bezel shadow + rim (behind the spiral).
    const float s = L.s, R = L.R, bw = L.bezel;
    r.circleShadow (L.cx, L.cy + 10 * s, R + bw, 26 * s, black.withAlpha (0.38f));
    r.ring (L.cx, L.cy, R + bw * 0.5f, bw + 1.0f, Paint (Color::hex (0x666B74), Color::hex (0x08090A)));
    r.ring (L.cx, L.cy, R + bw * 0.62f, bw * 0.5f, Paint (Color::hex (0x2C2F34), Color::hex (0x050506)));
    r.flush();

    // Spiral (GPU pass), drawn straight into the disc.
    SpiralPass::Params sp;
    sp.x = (L.cx - R) * curScale;
    sp.y = (L.cy - R) * curScale;
    sp.size = 2 * R * curScale;
    sp.fbHeight = fbH;
    sp.fftSize = analyzer.fftSize();
    sp.sampleRate = analyzer.sampleRate();
    sp.c0 = spiral::c0For (param (kTuning));
    sp.bandStyle = (int) param (kBandStyle);
    sp.edgePx = std::max (1.0f, curScale);
    spiral.draw (sp);
    gl::f.Viewport (0, 0, fbW, fbH);

    r.begin (fbW, fbH);
    drawDisc();
    drawKnobCard();
    drawToolbar();
    if (popoverAnim > 0.01f)
        drawPopover();

    // Resize grip.
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j <= i; ++j)
            r.circle (L.grip.right() - 4 * s - (float) j * 4.5f * s, L.grip.bottom() - 4 * s - (float) (i - j) * 4.5f * s, 1.1f * s,
                      Paint (ink3.withAlpha (0.8f)));
    r.flush();
}

void Editor::drawHeader()
{
    const float s = L.s;
    r.text ("MODERN", 28 * s, 34 * s, 10 * s, FontWeight::SemiBold, ink3, Align::Left, 2.6f * s);
    r.text ("SPIRAL", 26 * s, 64 * s, 30 * s, FontWeight::Bold, ink, Align::Left, -0.4f * s);

    // Readout pill: hovered pitch, or the strongest pitch.
    spiral::PitchInfo info = hoverPitch;
    const char* label = "CURSOR";
    if (! info.valid)
    {
        info = spiral::pitchFromFrequency (analyzer.peakFrequency(), param (kTuning));
        label = "PEAK";
    }

    const Rect p = L.readout;
    r.shadow (p.offset (0, 2 * s), p.h * 0.5f, 8 * s, black.withAlpha (0.10f));
    r.rect (p, p.h * 0.5f, Paint (white.withAlpha (0.92f), Color::hex (0xF3F4F6)));
    r.rectStroke (p, p.h * 0.5f, 1.0f, Paint (black.withAlpha (0.07f)));

    r.textIn (label, { p.x + 16 * s, p.y, 60 * s, p.h }, 9.5f * s, FontWeight::SemiBold, ink3, Align::Left, 1.6f * s);
    if (info.valid)
    {
        std::string note = std::string (spiral::noteName (info.noteIndex)) + std::to_string (info.octave);
        r.textIn (note, { p.x + 72 * s, p.y, 50 * s, p.h }, 15 * s, FontWeight::Bold, ink, Align::Left);
        const std::string hz = info.frequency < 100.0 ? fmt ("%.1f Hz", info.frequency) : fmt ("%.0f Hz", info.frequency);
        r.textIn (hz, { p.x + 118 * s, p.y, 64 * s, p.h }, 12 * s, FontWeight::SemiBold, ink2, Align::Left);
        char ct[16];
        std::snprintf (ct, sizeof ct, "%+d ct", info.cents);
        const Color cc = std::abs (info.cents) <= 5 ? Color::hex (0x1E9E5A) : ink2;
        r.textIn (ct, { p.right() - 16 * s - 48 * s, p.y, 48 * s, p.h }, 12 * s, FontWeight::SemiBold, cc, Align::Right);
    }
    else
    {
        r.textIn ("-", { p.x + 72 * s, p.y, 50 * s, p.h }, 15 * s, FontWeight::Bold, ink3, Align::Left);
    }
}

void Editor::drawDisc()
{
    const float s = L.s, R = L.R, cx = L.cx, cy = L.cy, bw = L.bezel;

    // The spiral fades into the black ring that carries the note names (like the original).
    r.vignette (cx, cy, R * 0.78f, R + 1.0f, black.withAlpha (0.94f));

    // Spokes.
    for (int k = 0; k < 12; ++k)
    {
        const float a = TWO_PI * (float) k / 12.0f, sa = std::sin (a), ca = -std::cos (a);
        r.line (cx + sa * R * 0.07f, cy + ca * R * 0.07f, cx + sa * R * 0.845f, cy + ca * R * 0.845f, 1.0f * s, white.withAlpha (0.07f));
    }
    r.circle (cx, cy, 4.5f * s, Paint (Color::hex (0x0B0B0C)));
    r.ring (cx, cy, 4.5f * s, 1.0f * s, Paint (white.withAlpha (0.14f)));

    // Note names; they glow with the energy of their pitch class.
    const auto& chroma = analyzer.chroma();
    const float fs = 14.0f * s;
    for (int k = 0; k < 12; ++k)
    {
        const float a = TWO_PI * (float) k / 12.0f;
        const float x = cx + std::sin (a) * R * 0.925f, y = cy - std::cos (a) * R * 0.925f;
        const float e = std::clamp (chroma[(size_t) k], 0.0f, 1.0f);
        if (e > 0.02f)
            r.circle (x, y, 15 * s, Paint::radial (accent.withAlpha (0.55f * e), accent.withAlpha (0.0f)));
        r.textIn (spiral::noteName (k), { x - 20 * s, y - 10 * s, 40 * s, 20 * s }, fs, FontWeight::SemiBold,
                  white.withAlpha (0.50f + 0.50f * e), Align::Centre);
    }

    // Bezel highlights over the disc edge.
    r.ring (cx, cy, R + 0.5f, 2.0f * s, Paint (black.withAlpha (0.9f)));
    r.ring (cx, cy, R + bw - 0.6f * s, 1.4f * s, Paint (white.withAlpha (0.55f), white.withAlpha (0.0f)));
    r.ring (cx, cy, R + 2.2f * s, 1.0f * s, Paint (white.withAlpha (0.10f), white.withAlpha (0.0f)));

    // Hover marker + floating label.
    if (hoverPitch.valid && mouseInside)
    {
        r.ring (mouseX, mouseY, 7 * s, 1.6f * s, Paint (white.withAlpha (0.95f)));
        r.ring (mouseX, mouseY, 8.6f * s, 1.2f * s, Paint (black.withAlpha (0.45f)));
        const std::string t = std::string (spiral::noteName (hoverPitch.noteIndex)) + std::to_string (hoverPitch.octave)
                              + (hoverPitch.frequency < 100 ? fmt ("  %.1f Hz", hoverPitch.frequency) : fmt ("  %.0f Hz", hoverPitch.frequency));
        const float tw = r.textWidth (t, 12 * s, FontWeight::SemiBold) + 20 * s;
        Rect tip { mouseX + 14 * s, mouseY - 34 * s, tw, 24 * s };
        if (tip.right() > L.W - 8 * s) tip.x = mouseX - 14 * s - tw;
        r.shadow (tip.offset (0, 2 * s), 12 * s, 8 * s, black.withAlpha (0.35f));
        r.rect (tip, 12 * s, Paint (Color::hex (0x17191D, 0.92f)));
        r.textIn (t, tip, 12 * s, FontWeight::SemiBold, white, Align::Centre);
    }
}

void Editor::drawKnobCard()
{
    const float s = L.s;
    const Rect c = L.knobCard;
    r.shadow (c.offset (0, 8 * s), 18 * s, 20 * s, black.withAlpha (0.26f));
    r.rect (c, 18 * s, Paint (cardFill, Color::hex (0xF1F2F4)));
    r.rectStroke (c, 18 * s, 1.0f, Paint (black.withAlpha (0.07f)));
    r.textIn ("VISUALISATION", { c.x, c.y + 10 * s, c.w, 18 * s }, 9.5f * s, FontWeight::SemiBold, ink3, Align::Centre, 1.4f * s);
    r.textIn ("COLOUR GAIN", { c.x, c.bottom() - 28 * s, c.w, 18 * s }, 10 * s, FontWeight::SemiBold, ink2, Align::Centre, 1.2f * s);

    const float x = L.knobX, y = L.knobY, R = L.knobR;
    const float n = (float) core.params.getNorm (kGain);
    const float a1 = knobA0 + n * knobSweep;

    r.ring (x, y, R - 4 * s, 7 * s, Paint (Color::hex (0x23262B)), knobA0, knobA0 + knobSweep);
    if (n > 0.001f)
    {
        r.ring (x, y, R - 4 * s, 15 * s, Paint (accent.withAlpha (0.10f + 0.12f * hoverKnob)), knobA0, a1);
        r.ring (x, y, R - 4 * s, 7 * s, Paint (accentHi, accent, 1.0f, 1.0f), knobA0, a1);
    }

    const float bodyR = R - 12 * s;
    r.circleShadow (x, y + 3 * s, bodyR, 6 * s, black.withAlpha (0.45f));
    r.circle (x, y, bodyR, Paint (Color::hex (0x474B53), Color::hex (0x141518)));
    r.ring (x, y, bodyR - 0.6f * s, 1.2f * s, Paint (white.withAlpha (0.22f + 0.10f * hoverKnob), white.withAlpha (0.0f)));

    const float px = x + std::sin (a1) * (bodyR - 6 * s), py = y - std::cos (a1) * (bodyR - 6 * s);
    r.circle (px, py, 2.4f * s, Paint (accentHi));

    const double g = param (kGain);
    r.textIn (g < 10.0 ? fmt ("%.1f", g) : fmt ("%.0f", g), { x - bodyR, y - bodyR, 2 * bodyR, 2 * bodyR },
              13 * s, FontWeight::Bold, white.withAlpha (0.95f), Align::Centre);

    if (drag == Drag::Knob)
    {
        const std::string t = fmt ("%.2f x", g);
        const float tw = r.textWidth (t, 12 * s, FontWeight::SemiBold) + 18 * s;
        const Rect tip { x - tw * 0.5f, c.y - 32 * s, tw, 24 * s };
        r.shadow (tip.offset (0, 2 * s), 12 * s, 8 * s, black.withAlpha (0.3f));
        r.rect (tip, 12 * s, Paint (Color::hex (0x17191D, 0.94f)));
        r.textIn (t, tip, 12 * s, FontWeight::SemiBold, white, Align::Centre);
    }
}

void Editor::drawToolbar()
{
    const float s = L.s;
    auto button = [&] (Rect b, bool on, float hover)
    {
        r.circleShadow (b.cx(), b.cy() + 3 * s, b.w * 0.5f, 8 * s, black.withAlpha (0.20f + 0.08f * hover));
        if (on) r.circle (b.cx(), b.cy(), b.w * 0.5f, Paint (accentHi, accent));
        else    r.circle (b.cx(), b.cy(), b.w * 0.5f, Paint (white, Color::hex (0xEEF0F2)));
        r.ring (b.cx(), b.cy(), b.w * 0.5f - 0.5f, 1.0f, Paint (black.withAlpha (on ? 0.10f : 0.08f)));
    };

    // Freeze (snowflake).
    const bool frozen = param (kFreeze) > 0.5f;
    button (L.freezeBtn, frozen, hoverFreeze);
    {
        const float cx = L.freezeBtn.cx(), cy = L.freezeBtn.cy(), len = 9 * s;
        const Color ic = frozen ? white : ink2;
        for (int i = 0; i < 3; ++i)
        {
            const float a = PI / 3.0f * (float) i;
            const float dx = std::sin (a) * len, dy = -std::cos (a) * len;
            r.line (cx - dx, cy - dy, cx + dx, cy + dy, 1.7f * s, ic);
            for (int sgn = -1; sgn <= 1; sgn += 2)
            {
                const float tx = cx + dx * 0.62f * (float) sgn, ty = cy + dy * 0.62f * (float) sgn;
                const float b1 = a + (sgn > 0 ? 0.0f : PI);
                r.line (tx, ty, tx + std::sin (b1 + 0.7f) * 3.4f * s, ty - std::cos (b1 + 0.7f) * 3.4f * s, 1.4f * s, ic);
                r.line (tx, ty, tx + std::sin (b1 - 0.7f) * 3.4f * s, ty - std::cos (b1 - 0.7f) * 3.4f * s, 1.4f * s, ic);
            }
        }
    }

    // Settings (sliders icon).
    button (L.settingsBtn, popoverOpen, hoverSettings);
    {
        const float cx = L.settingsBtn.cx(), cy = L.settingsBtn.cy();
        const Color ic = popoverOpen ? white : ink2;
        const float knobs[3] = { -3.5f, 3.5f, -1.0f };
        for (int i = 0; i < 3; ++i)
        {
            const float y = cy + (float) (i - 1) * 5.5f * s;
            r.line (cx - 8 * s, y, cx + 8 * s, y, 1.6f * s, ic);
            r.circle (cx + knobs[i] * s, y, 2.6f * s, Paint (ic));
        }
    }
}

void Editor::drawSegmented (Rect b, const char* a, const char* c, int selected, float alpha)
{
    const float s = L.s;
    r.rect (b, 9 * s, Paint (trackFill.withAlpha (alpha)));
    Rect pill { b.x + 3 * s + (selected ? b.w * 0.5f : 0.0f), b.y + 3 * s, b.w * 0.5f - 6 * s, b.h - 6 * s };
    r.shadow (pill.offset (0, 1 * s), 7 * s, 4 * s, black.withAlpha (0.16f * alpha));
    r.rect (pill, 7 * s, Paint (white.withAlpha (alpha)));
    r.textIn (a, { b.x, b.y, b.w * 0.5f, b.h }, 11.5f * s, FontWeight::SemiBold, (selected == 0 ? ink : ink2).withAlpha (alpha), Align::Centre);
    r.textIn (c, { b.cx(), b.y, b.w * 0.5f, b.h }, 11.5f * s, FontWeight::SemiBold, (selected == 1 ? ink : ink2).withAlpha (alpha), Align::Centre);
}

void Editor::drawPopover()
{
    const float s = L.s, t = popoverAnim;
    const float lift = (1.0f - t) * 10 * s;
    const Rect p = L.popover.offset (0, lift);
    const float dy = lift;

    r.shadow (p.offset (0, 10 * s), 18 * s, 26 * s, black.withAlpha (0.28f * t));
    r.rect (p, 18 * s, Paint (cardFill.withAlpha (t), Color::hex (0xF3F4F6, t)));
    r.rectStroke (p, 18 * s, 1.0f, Paint (black.withAlpha (0.07f * t)));

    r.text ("DISPLAY", p.x + 20 * s, p.y + 30 * s, 10 * s, FontWeight::SemiBold, ink3.withAlpha (t), Align::Left, 2.0f * s);

    auto label = [&] (const char* txt, float y) { r.textIn (txt, { p.x + 20 * s, y + dy, 90 * s, 30 * s }, 12 * s, FontWeight::SemiBold, ink2.withAlpha (t), Align::Left); };
    label ("Colours", L.segColour.y);
    label ("Bands", L.segBands.y);
    label ("Persistence", L.decayTrack.cy() - 15 * s);
    label ("A4 tuning", L.tuneValue.y - 1 * s);

    drawSegmented (L.segColour.offset (0, dy), "Frequency", "Stereo", (int) param (kColourMode), t);
    drawSegmented (L.segBands.offset (0, dy), "Smooth", "Sharp", (int) param (kBandStyle), t);

    // Persistence slider.
    const Rect tr = L.decayTrack.offset (0, dy);
    const float v = param (kDecay) / 0.98f;
    r.rect (tr, tr.h * 0.5f, Paint (Color::hex (0xDFE2E7, t)));
    r.rect ({ tr.x, tr.y, tr.w * v, tr.h }, tr.h * 0.5f, Paint (accentHi.withAlpha (t), accent.withAlpha (t), 1, 0));
    const float tx = tr.x + tr.w * v;
    r.circleShadow (tx, tr.cy() + 1.5f * s, 8 * s, 4 * s, black.withAlpha (0.25f * t));
    r.circle (tx, tr.cy(), 8 * s, Paint (white.withAlpha (t)));
    r.ring (tx, tr.cy(), 7.5f * s, 1.5f * s, Paint (accent.withAlpha (t)));
    r.textIn (fmt ("%.0f%%", param (kDecay) * 100.0), { tr.right() + 10 * s, tr.cy() - 10 * s, 40 * s, 20 * s },
              11.5f * s, FontWeight::SemiBold, ink.withAlpha (t), Align::Right);

    // A4 stepper.
    auto stepBtn = [&] (Rect b, bool plus)
    {
        b = b.offset (0, dy);
        r.rect (b, 8 * s, Paint (trackFill.withAlpha (t)));
        r.line (b.cx() - 5 * s, b.cy(), b.cx() + 5 * s, b.cy(), 1.8f * s, ink2.withAlpha (t));
        if (plus) r.line (b.cx(), b.cy() - 5 * s, b.cx(), b.cy() + 5 * s, 1.8f * s, ink2.withAlpha (t));
    };
    stepBtn (L.tuneMinus, false);
    stepBtn (L.tunePlus, true);
    const Rect tv = L.tuneValue.offset (0, dy);
    r.rect (tv, 8 * s, Paint (white.withAlpha (t)));
    r.rectStroke (tv, 8 * s, 1.0f, Paint (black.withAlpha (0.08f * t)));
    r.textIn (fmt ("%.1f Hz", param (kTuning)), tv, 12 * s, FontWeight::SemiBold, ink.withAlpha (t), Align::Centre);
}
} // namespace ms::ui
