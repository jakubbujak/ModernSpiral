// macOS: NSView + NSOpenGLContext (3.2 core profile) driven by a dedicated render thread.
// Compiled into each plug-in binary with a unique MS_OBJC_SUFFIX so Objective-C class names
// never collide when several builds are loaded into one host.
#if defined(__APPLE__)
#define GL_SILENCE_DEPRECATION
#import <Cocoa/Cocoa.h>
#include <OpenGL/OpenGL.h>
#include <dlfcn.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

#include "PlatformView.h"

#ifndef MS_OBJC_SUFFIX
#define MS_OBJC_SUFFIX Default
#endif
#define MS_CONCAT2(a, b) a##b
#define MS_CONCAT(a, b) MS_CONCAT2 (a, b)
#define MSSpiralNSView MS_CONCAT (MSSpiralNSView_, MS_OBJC_SUFFIX)

namespace ms { class PlatformViewCocoa; }

@interface MSSpiralNSView : NSView
{
@public
    ms::PlatformViewCocoa* owner;
    NSTrackingArea* trackingArea;
}
@end

namespace ms
{
namespace
{
void* loadGL (const char* name) { return dlsym (RTLD_DEFAULT, name); }
}

class PlatformViewCocoa final : public PlatformView
{
public:
    PlatformViewCocoa (NSView* parent, SpiralCore& c, ViewHost& h, int w, int lh, float hint)
        : core (c), host (h), editor (c), logicalW (w), logicalH (lh)
    {
        (void) hint;   // macOS sizes are in points; the backing scale comes from the window
        view = [[MSSpiralNSView alloc] initWithFrame:NSMakeRect (0, 0, w, lh)];
        view->owner = this;
        [view setWantsBestResolutionOpenGLSurface:YES];
        [parent addSubview:view];

        const NSOpenGLPixelFormatAttribute attrs[] = {
            NSOpenGLPFAOpenGLProfile, NSOpenGLProfileVersion3_2Core, NSOpenGLPFADoubleBuffer,
            NSOpenGLPFAColorSize, 24, NSOpenGLPFAAlphaSize, 8, NSOpenGLPFAAccelerated, 0 };
        NSOpenGLPixelFormat* pf = [[NSOpenGLPixelFormat alloc] initWithAttributes:attrs];
        context = [[NSOpenGLContext alloc] initWithFormat:pf shareContext:nil];
        [pf release];
        [context setView:view];
        GLint one = 1;
        [context setValues:&one forParameter:NSOpenGLContextParameterSwapInterval];

        updateScale();
        core.setEditorOpen (true);

        timer = [[NSTimer scheduledTimerWithTimeInterval:1.0 / 30.0 repeats:YES block:^ (NSTimer*) { this->drain(); }] retain];
        running = true;
        renderThread = std::thread ([this] { renderLoop(); });
    }

    ~PlatformViewCocoa() override
    {
        running = false;
        wake.notify_all();
        if (renderThread.joinable()) renderThread.join();
        [timer invalidate];
        [timer release];
        core.setEditorOpen (false);
        view->owner = nullptr;
        [context clearDrawable];
        [context release];
        [view removeFromSuperview];
        [view release];
    }

    void setLogicalSize (int w, int h) override
    {
        logicalW = w;
        logicalH = h;
        [view setFrameSize:NSMakeSize (w, h)];
        updateContext();
        updateScale();
    }

    void setScaleHint (float) override {}
    float getScale() const override { return scale; }

    bool forwardKey (uint32_t codepoint, ui::Key key) override
    {
        if (! editor.wantsKeyboard()) return false;
        ui::InputEvent e;
        e.type = key != ui::Key::NoKey ? ui::InputEvent::KeyDown : ui::InputEvent::Char;
        e.key = key;
        e.codepoint = codepoint;
        push (e);
        return true;
    }

    // ---- called from the NSView (main thread) ---------------------------------------------
    void updateScale()
    {
        const float s = view.window != nil ? (float) view.window.backingScaleFactor : 1.0f;
        scale = s > 0.0f ? s : 1.0f;
        editor.setSize (logicalW, logicalH, scale);
        updateContext();
    }

    void updateContext()
    {
        CGLContextObj cgl = [context CGLContextObj];
        CGLLockContext (cgl);
        [context update];
        CGLUnlockContext (cgl);
    }

    void mouse (NSEvent* ev, ui::InputEvent::Type type)
    {
        const NSPoint p = [view convertPoint:[ev locationInWindow] fromView:nil];
        ui::InputEvent e;
        e.type = type;
        e.x = (float) p.x;
        e.y = (float) p.y;   // flipped view: y down
        e.shift = ([ev modifierFlags] & NSEventModifierFlagShift) != 0;
        e.ctrl = ([ev modifierFlags] & NSEventModifierFlagCommand) != 0;
        if (type == ui::InputEvent::Down) e.doubleClick = [ev clickCount] >= 2;
        if (type == ui::InputEvent::Wheel)
            e.wheel = (float) ([ev hasPreciseScrollingDeltas] ? [ev scrollingDeltaY] / 12.0 : [ev scrollingDeltaY]);
        push (e);
        updateCursor();
    }

    bool key (NSEvent* ev)
    {
        if (! editor.wantsKeyboard()) return false;
        NSString* chars = [ev characters];
        for (NSUInteger i = 0; i < [chars length]; ++i)
        {
            const unichar ch = [chars characterAtIndex:i];
            ui::Key k = ui::Key::NoKey;
            switch (ch)
            {
                case 13: case 3: k = ui::Key::Enter; break;
                case 27: k = ui::Key::Escape; break;
                case 127: case 8: k = ui::Key::Backspace; break;
                case 9: k = ui::Key::Tab; break;
                case NSDeleteFunctionKey: k = ui::Key::Delete; break;
                case NSLeftArrowFunctionKey: k = ui::Key::Left; break;
                case NSRightArrowFunctionKey: k = ui::Key::Right; break;
                default: break;
            }
            forwardKey (k == ui::Key::NoKey ? (uint32_t) ch : 0, k);
        }
        return true;
    }

    void updateCursor()
    {
        switch (editor.cursor())
        {
            case ui::Cursor::Hand: [[NSCursor pointingHandCursor] set]; break;
            case ui::Cursor::Grab: [[NSCursor closedHandCursor] set]; break;
            case ui::Cursor::Text: [[NSCursor IBeamCursor] set]; break;
            case ui::Cursor::ResizeNWSE: [[NSCursor crosshairCursor] set]; break;
            default: [[NSCursor arrowCursor] set]; break;
        }
    }

private:
    void push (const ui::InputEvent& e)
    {
        editor.pushEvent (e);
        wake.notify_all();
    }

    void drain()
    {
        bool save = false;
        ui::UiCommand c;
        for (;;)
        {
            {
                std::lock_guard<std::mutex> g (pendingLock);
                if (pending.empty()) break;
                c = pending.front();
                pending.pop_front();
            }
            switch (c.type)
            {
                case ui::UiCommand::BeginEdit: host.beginEdit (c.id); break;
                case ui::UiCommand::PerformEdit: host.performEdit (c.id, c.plain); break;
                case ui::UiCommand::EndEdit: host.endEdit (c.id); break;
                case ui::UiCommand::Resize:
                    if (host.requestResize (c.width, c.height)) setLogicalSize (c.width, c.height);
                    break;
                case ui::UiCommand::Focus:
                    if (view.window != nil) { previousResponder = view.window.firstResponder; [view.window makeFirstResponder:view]; }
                    break;
                case ui::UiCommand::Unfocus:
                    if (view.window != nil && view.window.firstResponder == view)
                        [view.window makeFirstResponder:previousResponder];
                    previousResponder = nil;
                    break;
                case ui::UiCommand::SavePrefs: save = true; break;
            }
        }
        if (save) core.savePreferences();
    }

    void renderLoop()
    {
        CGLContextObj cgl = [context CGLContextObj];
        CGLLockContext (cgl);
        [context makeCurrentContext];
        const bool ok = gl::load (&loadGL) && editor.initGL();
        CGLUnlockContext (cgl);

        using clock = std::chrono::steady_clock;
        const auto t0 = clock::now();
        auto next = t0;
        while (ok && running.load())
        {
            const double now = std::chrono::duration<double> (clock::now() - t0).count();
            CGLLockContext (cgl);
            [context makeCurrentContext];
            if (editor.frame (now))
                [context flushBuffer];
            CGLUnlockContext (cgl);

            ui::UiCommand c;
            while (editor.popCommand (c))
            {
                std::lock_guard<std::mutex> g (pendingLock);
                pending.push_back (c);
            }

            next += std::chrono::microseconds (16667);
            if (next < clock::now()) next = clock::now();
            std::unique_lock<std::mutex> lk (wakeLock);
            wake.wait_until (lk, next);
        }

        CGLLockContext (cgl);
        [context makeCurrentContext];
        if (ok) editor.shutdownGL();
        [NSOpenGLContext clearCurrentContext];
        CGLUnlockContext (cgl);
    }

    SpiralCore& core;
    ViewHost& host;
    ui::Editor editor;
    MSSpiralNSView* view = nil;
    NSOpenGLContext* context = nil;
    NSTimer* timer = nil;
    NSResponder* previousResponder = nil;
    std::thread renderThread;
    std::atomic<bool> running { false };
    std::mutex wakeLock, pendingLock;
    std::condition_variable wake;
    std::deque<ui::UiCommand> pending;
    int logicalW, logicalH;
    float scale = 1.0f;
};

std::unique_ptr<PlatformView> PlatformView::create (void* parent, SpiralCore& core, ViewHost& host, int w, int h, float scaleHint)
{
    return std::make_unique<PlatformViewCocoa> ((NSView*) parent, core, host, w, h, scaleHint);
}
} // namespace ms

@implementation MSSpiralNSView
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent*)e { (void) e; return YES; }
- (void)updateTrackingAreas
{
    if (trackingArea != nil) { [self removeTrackingArea:trackingArea]; [trackingArea release]; }
    trackingArea = [[NSTrackingArea alloc] initWithRect:[self bounds]
                                                options:NSTrackingMouseMoved | NSTrackingMouseEnteredAndExited | NSTrackingActiveAlways | NSTrackingInVisibleRect
                                                  owner:self userInfo:nil];
    [self addTrackingArea:trackingArea];
    [super updateTrackingAreas];
}
- (void)dealloc
{
    if (trackingArea != nil) [trackingArea release];
    [super dealloc];
}
- (void)viewDidMoveToWindow { if (owner) owner->updateScale(); }
- (void)viewDidChangeBackingProperties { if (owner) owner->updateScale(); }
- (void)mouseMoved:(NSEvent*)e     { if (owner) owner->mouse (e, ms::ui::InputEvent::Move); }
- (void)mouseDragged:(NSEvent*)e   { if (owner) owner->mouse (e, ms::ui::InputEvent::Move); }
- (void)mouseDown:(NSEvent*)e      { if (owner) owner->mouse (e, ms::ui::InputEvent::Down); }
- (void)mouseUp:(NSEvent*)e        { if (owner) owner->mouse (e, ms::ui::InputEvent::Up); }
- (void)mouseExited:(NSEvent*)e    { if (owner) owner->mouse (e, ms::ui::InputEvent::Leave); }
- (void)scrollWheel:(NSEvent*)e    { if (owner) owner->mouse (e, ms::ui::InputEvent::Wheel); }
- (void)keyDown:(NSEvent*)e        { if (! owner || ! owner->key (e)) [super keyDown:e]; }
@end
#endif
