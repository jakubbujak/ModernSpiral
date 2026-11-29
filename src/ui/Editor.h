#pragma once

#include <atomic>
#include <deque>
#include <mutex>
#include <string>
#include "../core/Analyzer.h"
#include "../core/SpiralCore.h"
#include "../core/SpiralGeometry.h"
#include "Renderer.h"
#include "SpiralPass.h"

namespace ms::ui
{
enum class Key : uint8_t { NoKey, Enter, Escape, Backspace, Delete, Left, Right, Tab };

struct InputEvent
{
    enum Type : uint8_t { Move, Down, Up, Wheel, Leave, Char, KeyDown } type = Move;
    float x = 0, y = 0;     // logical px
    float wheel = 0;        // notches, positive = up
    bool doubleClick = false, shift = false, ctrl = false;   // ctrl = Ctrl (Win/Linux) or Cmd (macOS)
    uint32_t codepoint = 0;
    Key key = Key::NoKey;
};

// Requests that must run on the host's UI thread.
struct UiCommand
{
    enum Type : uint8_t { BeginEdit, PerformEdit, EndEdit, Resize, Focus, Unfocus, SavePrefs } type = PerformEdit;
    uint32_t id = 0;
    double plain = 0.0;
    int width = 0, height = 0;   // logical px, for Resize
};

enum class Cursor : int { Arrow, Hand, ResizeNWSE, Grab, Text };

// The complete plugin UI. Drawing, analysis and interaction run on the render thread; the
// platform window forwards input and executes UiCommands on the host UI thread.
class Editor
{
public:
    static constexpr int baseW = SpiralCore::defaultWidth, baseH = SpiralCore::defaultHeight;
    static constexpr float minScale = 0.7f, maxScale = 3.0f;

    explicit Editor (SpiralCore& core);

    // ---- UI thread ------------------------------------------------------------------------
    void setSize (int logicalW, int logicalH, float pixelScale) noexcept;
    void pushEvent (const InputEvent& e);
    bool popCommand (UiCommand& out);
    Cursor cursor() const noexcept { return (Cursor) cursorState.load (std::memory_order_relaxed); }
    bool wantsKeyboard() const noexcept { return keyboardWanted.load (std::memory_order_relaxed); }
    static void constrain (int& w, int& h) noexcept;

    // ---- render thread --------------------------------------------------------------------
    bool initGL();
    void shutdownGL();
    bool frame (double nowSeconds);   // true when a new image was drawn

    struct Theme
    {
        Color bgTop, bgBottom, sheen, ink, ink2, ink3, card, cardBottom, cardStroke, track, trackStrong,
              rimTop, rimBottom, rimLip, button, buttonBottom, tip, field;
        float shadow;
    };

private:
    struct Layout
    {
        float s = 1, W = 0, H = 0;
        float cx = 0, cy = 0, R = 0, bezel = 0;
        Rect knobCard, freezeBtn, settingsBtn, popover, grip, gainField;
        float knobX = 0, knobY = 0, knobR = 0;
        Rect segColour, segBands, segTheme, decayTrack, decayValue, tuneMinus, tunePlus, tuneValue;
    };
    enum class Field { None, Gain, Decay, Tuning };
    enum class Drag { None, Knob, Decay, Tuning, Grip };

    void computeLayout();
    void handle (const InputEvent& e);
    void handleKey (const InputEvent& e);
    void startEditing (Field f);
    void commitEditing (bool apply);
    Rect fieldRect (Field f) const;

    void draw (double now);
    void drawBackLayer();
    void drawFrontLayer();
    void drawLogo();
    void drawReadouts();
    void drawNotes();
    void drawKnob();
    void drawToolbar();
    void drawPopover();
    void drawSegmented (Rect r, const char* a, const char* b, int selected, float alpha);
    void drawEditField (double now);

    void edit (uint32_t id, double plain);
    void beginEdit (uint32_t id);
    void performEdit (uint32_t id, double plain);
    void endEdit (uint32_t id);
    void command (const UiCommand& c);

    float param (uint32_t id) const { return core.params.get (id); }
    bool inDisc (float x, float y) const;
    const Theme& theme() const;

    SpiralCore& core;
    Renderer r;
    SpiralPass spiral;
    Analyzer analyzer;
    Layer backLayer, frontLayer;
    bool glReady = false, staticDirty = true;

    // cross-thread
    std::atomic<int> reqW { baseW }, reqH { baseH };
    std::atomic<float> reqScale { 1.0f };
    std::atomic<int> cursorState { 0 };
    std::atomic<bool> keyboardWanted { false };
    std::mutex queueLock;
    std::deque<InputEvent> events;
    std::deque<UiCommand> commands;

    // render-thread state
    Layout L;
    int curW = 0, curH = 0;
    float curScale = 0.0f;
    int curTheme = -1;
    double lastResize = 0.0, lastAnalysis = 0.0, lastPeakUpdate = 0.0, animTime = 0.0;
    uint32_t lastParamVersion = ~0u;
    bool needsDraw = true;

    Drag drag = Drag::None;
    float dragStartX = 0, dragStartY = 0;
    double dragStartValue = 0;
    int dragStartW = 0;

    Field editing = Field::None;
    std::string editText;
    bool editSelectAll = false;

    float mouseX = -1000, mouseY = -1000;
    bool mouseInside = false;
    bool popoverOpen = false;
    float popoverAnim = 0, hoverKnob = 0, hoverFreeze = 0, hoverSettings = 0;
    spiral::PitchInfo hoverPitch, peakPitch;
};
} // namespace ms::ui
