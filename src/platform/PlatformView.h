#pragma once

#include <memory>
#include "../ui/Editor.h"

namespace ms
{
// Callbacks into the plugin format, always invoked on the host's UI thread.
class ViewHost
{
public:
    virtual ~ViewHost() = default;
    virtual void beginEdit (uint32_t id) = 0;
    virtual void performEdit (uint32_t id, double plain) = 0;
    virtual void endEdit (uint32_t id) = 0;
    // Ask the host to resize the editor to this LOGICAL size. Return true if accepted.
    virtual bool requestResize (int logicalW, int logicalH) = 0;
};

// Native child view hosting the OpenGL editor. Owns a render thread that runs ui::Editor.
class PlatformView
{
public:
    virtual ~PlatformView() = default;

    // parent: HWND (Windows), NSView* (macOS) or X11 Window id (Linux).
    static std::unique_ptr<PlatformView> create (void* parent, SpiralCore& core, ViewHost& host,
                                                 int logicalW, int logicalH, float scaleHint);

    // New size in LOGICAL pixels (the view converts to physical with its scale).
    virtual void setLogicalSize (int w, int h) = 0;
    virtual void setScaleHint (float scale) = 0;
    virtual float getScale() const = 0;

    // Keys delivered by the host instead of the OS (e.g. VST3 onKeyDown). Returns true if used.
    virtual bool forwardKey (uint32_t codepoint, ui::Key key) { (void) codepoint; (void) key; return false; }
    // Host timer tick on the UI thread (Linux: hosts drive plug-in timers). Executes UiCommands.
    virtual void idle() {}
};
} // namespace ms
