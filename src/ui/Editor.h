#pragma once

#include <atomic>
#include <deque>
#include <mutex>
#include "../core/Analyzer.h"
#include "../core/SpiralCore.h"
#include "../core/SpiralGeometry.h"
#include "Renderer.h"
#include "SpiralPass.h"

namespace ms::ui
{
struct InputEvent
{
    enum Type : uint8_t { Move, Down, Up, Wheel, Leave } type = Move;
    float x = 0, y = 0;     // logical px
    float wheel = 0;        // notches, positive = up
    bool doubleClick = false, shift = false;
};

// Requests from the editor that must be executed on the host's UI thread.
struct UiCommand
{
    enum Type : uint8_t { BeginEdit, PerformEdit, EndEdit, Resize } type = PerformEdit;
    uint32_t id = 0;
    double plain = 0.0;
    int width = 0, height = 0;   // logical px, for Resize
};

enum class Cursor : int { Arrow, Hand, ResizeNWSE, Grab };

// The complete plugin UI. All drawing, analysis and interaction logic runs on the render thread;
// the platform window only forwards input and executes UiCommands on the UI thread.
class Editor
{
public:
    static constexpr int baseW = SpiralCore::defaultWidth, baseH = SpiralCore::defaultHeight;
    static constexpr float minScale = 0.65f, maxScale = 3.0f;

    explicit Editor (SpiralCore& core);

    // ---- UI thread ------------------------------------------------------------------------
    void setSize (int logicalW, int logicalH, float pixelScale) noexcept;
    void pushEvent (const InputEvent& e);
    bool popCommand (UiCommand& out);
    Cursor cursor() const noexcept { return (Cursor) cursorState.load (std::memory_order_relaxed); }
    static void constrain (int& w, int& h) noexcept;   // keep aspect ratio and limits (logical)

    // ---- render thread --------------------------------------------------------------------
    bool initGL();
    void shutdownGL();
    // Returns true when a new image was drawn and the caller should present it.
    bool frame (double nowSeconds);

private:
    // layout
    struct Layout
    {
        float s = 1;                 // UI scale relative to the base size
        float W = 0, H = 0;
        float cx = 0, cy = 0, R = 0, bezel = 0;
        Rect readout, knobCard, freezeBtn, settingsBtn, popover, grip;
        float knobX = 0, knobY = 0, knobR = 0;
        Rect segColour, segBands, decayTrack, tuneMinus, tunePlus, tuneValue;
    };
    void computeLayout();

    void handle (const InputEvent& e, double now);
    void draw (double now);
    void drawHeader();
    void drawDisc();
    void drawKnobCard();
    void drawToolbar();
    void drawPopover();
    void drawSegmented (Rect r, const char* a, const char* b, int selected, float alpha);

    void edit (uint32_t id, double plain);                 // begin + perform + end
    void beginEdit (uint32_t id);
    void performEdit (uint32_t id, double plain);
    void endEdit (uint32_t id);
    void command (const UiCommand& c);

    float param (uint32_t id) const { return core.params.get (id); }
    bool inDisc (float x, float y) const;

    SpiralCore& core;
    Renderer r;
    SpiralPass spiral;
    Analyzer analyzer;
    bool glReady = false;

    // cross-thread
    std::atomic<int> reqW { baseW }, reqH { baseH };
    std::atomic<float> reqScale { 1.0f };
    std::atomic<int> cursorState { 0 };
    std::mutex queueLock;
    std::deque<InputEvent> events;
    std::deque<UiCommand> commands;

    // render-thread state
    Layout L;
    int curW = 0, curH = 0;
    float curScale = 0.0f;
    uint32_t lastParamVersion = ~0u;
    double lastAnalysis = 0.0, lastDraw = 0.0;
    bool needsDraw = true;

    enum class Drag { None, Knob, Decay, Tuning, Grip };
    Drag drag = Drag::None;
    float dragStartX = 0, dragStartY = 0;
    double dragStartValue = 0;
    int dragStartW = 0;

    float mouseX = -1, mouseY = -1;
    bool mouseInside = false;
    bool popoverOpen = false;
    float popoverAnim = 0.0f;        // 0..1
    float hoverKnob = 0, hoverFreeze = 0, hoverSettings = 0;
    double animTime = 0.0;
    spiral::PitchInfo hoverPitch;
};
} // namespace ms::ui
