// Linux: X11 child window + GLX 3.3 core context, owned entirely by a render thread with its own
// Display connection. Host-facing commands run on the UI thread through idle() (host timers).
#if defined(__linux__)
#include "PlatformView.h"   // before X11: Xlib defines macros such as None and True

#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/cursorfont.h>
#include <X11/keysym.h>
#include <GL/glx.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

namespace ms
{
namespace
{
void* loadGL (const char* name) { return reinterpret_cast<void*> (glXGetProcAddressARB (reinterpret_cast<const GLubyte*> (name))); }

using CreateContextAttribsFn = GLXContext (*) (Display*, GLXFBConfig, GLXContext, Bool, const int*);
using SwapIntervalEXTFn = void (*) (Display*, GLXDrawable, int);
constexpr int GLX_CONTEXT_MAJOR = 0x2091, GLX_CONTEXT_MINOR = 0x2092, GLX_PROFILE_MASK = 0x9126, GLX_CORE_BIT = 0x0001;

class PlatformViewX11 final : public PlatformView
{
public:
    PlatformViewX11 (unsigned long parent, SpiralCore& c, ViewHost& h, int w, int lh, float hint)
        : core (c), host (h), editor (c), parentWindow (parent)
    {
        scale = hint > 0.0f ? hint : 1.0f;
        reqW = w;
        reqH = lh;
        editor.setSize (w, lh, scale);
        core.setEditorOpen (true);
        running = true;
        renderThread = std::thread ([this] { renderLoop(); });
    }

    ~PlatformViewX11() override
    {
        running = false;
        wake.notify_all();
        if (renderThread.joinable()) renderThread.join();
        core.setEditorOpen (false);
    }

    void setLogicalSize (int w, int h) override
    {
        reqW = w;
        reqH = h;
        editor.setSize (w, h, scale);
        wake.notify_all();
    }

    void setScaleHint (float s) override
    {
        if (s > 0.0f) { scale = s; editor.setSize (reqW.load(), reqH.load(), scale); }
    }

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

    void idle() override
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
                case ui::UiCommand::Focus: focusRequest = 1; wake.notify_all(); break;
                case ui::UiCommand::Unfocus: focusRequest = 2; wake.notify_all(); break;
                case ui::UiCommand::SavePrefs: save = true; break;
            }
        }
        if (save) core.savePreferences();
    }

private:
    void push (const ui::InputEvent& e)
    {
        editor.pushEvent (e);
        wake.notify_all();
    }

    void handle (Display* dpy, XEvent& ev)
    {
        ui::InputEvent e;
        switch (ev.type)
        {
            case MotionNotify:
                e.type = ui::InputEvent::Move;
                e.x = (float) ev.xmotion.x / scale; e.y = (float) ev.xmotion.y / scale;
                e.shift = (ev.xmotion.state & ShiftMask) != 0;
                push (e);
                break;
            case ButtonPress:
            case ButtonRelease:
            {
                e.x = (float) ev.xbutton.x / scale; e.y = (float) ev.xbutton.y / scale;
                e.shift = (ev.xbutton.state & ShiftMask) != 0;
                e.ctrl = (ev.xbutton.state & ControlMask) != 0;
                if (ev.xbutton.button == 4 || ev.xbutton.button == 5)
                {
                    if (ev.type == ButtonRelease) break;
                    e.type = ui::InputEvent::Wheel;
                    e.wheel = ev.xbutton.button == 4 ? 1.0f : -1.0f;
                }
                else if (ev.xbutton.button == 1)
                {
                    e.type = ev.type == ButtonPress ? ui::InputEvent::Down : ui::InputEvent::Up;
                    if (ev.type == ButtonPress)
                    {
                        const Time t = ev.xbutton.time;
                        e.doubleClick = t - lastClick < 400 && std::abs (e.x - lastClickX) < 4 && std::abs (e.y - lastClickY) < 4;
                        lastClick = e.doubleClick ? 0 : t;
                        lastClickX = e.x; lastClickY = e.y;
                    }
                }
                else break;
                push (e);
                break;
            }
            case LeaveNotify:
                e.type = ui::InputEvent::Leave;
                e.x = e.y = -1000.0f;
                push (e);
                break;
            case KeyPress:
            {
                char buf[16] = {};
                KeySym sym = 0;
                const int n = XLookupString (&ev.xkey, buf, sizeof buf, &sym, nullptr);
                ui::Key k = ui::Key::NoKey;
                switch (sym)
                {
                    case XK_Return: case XK_KP_Enter: k = ui::Key::Enter; break;
                    case XK_Escape: k = ui::Key::Escape; break;
                    case XK_BackSpace: k = ui::Key::Backspace; break;
                    case XK_Delete: k = ui::Key::Delete; break;
                    case XK_Left: k = ui::Key::Left; break;
                    case XK_Right: k = ui::Key::Right; break;
                    case XK_Tab: k = ui::Key::Tab; break;
                    default: break;
                }
                if (k != ui::Key::NoKey) forwardKey (0, k);
                else for (int i = 0; i < n; ++i) forwardKey ((unsigned char) buf[i], ui::Key::NoKey);
                break;
            }
            default: break;
        }
        (void) dpy;
    }

    void renderLoop()
    {
        Display* dpy = XOpenDisplay (nullptr);
        if (dpy == nullptr) return;

        const int fbAttribs[] = { GLX_X_RENDERABLE, True, GLX_DRAWABLE_TYPE, GLX_WINDOW_BIT, GLX_RENDER_TYPE, GLX_RGBA_BIT,
                                  GLX_RED_SIZE, 8, GLX_GREEN_SIZE, 8, GLX_BLUE_SIZE, 8, GLX_ALPHA_SIZE, 8,
                                  GLX_DOUBLEBUFFER, True, None };
        int count = 0;
        GLXFBConfig* configs = glXChooseFBConfig (dpy, DefaultScreen (dpy), fbAttribs, &count);
        if (configs == nullptr || count == 0) { XCloseDisplay (dpy); return; }
        GLXFBConfig fbc = configs[0];
        XFree (configs);
        XVisualInfo* vi = glXGetVisualFromFBConfig (dpy, fbc);

        XSetWindowAttributes swa {};
        swa.colormap = XCreateColormap (dpy, (Window) parentWindow, vi->visual, AllocNone);
        swa.event_mask = PointerMotionMask | ButtonPressMask | ButtonReleaseMask | LeaveWindowMask | KeyPressMask | ExposureMask | StructureNotifyMask;
        int curW = reqW.load(), curH = reqH.load();
        Window win = XCreateWindow (dpy, (Window) parentWindow, 0, 0, (unsigned) std::lround (curW * scale), (unsigned) std::lround (curH * scale), 0,
                                    vi->depth, InputOutput, vi->visual, CWColormap | CWEventMask | CWBorderPixel, &swa);
        XFree (vi);
        XMapWindow (dpy, win);
        XFlush (dpy);

        GLXContext ctx = nullptr;
        if (auto create = reinterpret_cast<CreateContextAttribsFn> (loadGL ("glXCreateContextAttribsARB")))
        {
            const int ca[] = { GLX_CONTEXT_MAJOR, 3, GLX_CONTEXT_MINOR, 3, GLX_PROFILE_MASK, GLX_CORE_BIT, None };
            ctx = create (dpy, fbc, nullptr, True, ca);
        }

        Cursor cursors[5] = { XCreateFontCursor (dpy, XC_left_ptr), XCreateFontCursor (dpy, XC_hand2), XCreateFontCursor (dpy, XC_bottom_right_corner),
                              XCreateFontCursor (dpy, XC_fleur), XCreateFontCursor (dpy, XC_xterm) };
        int currentCursor = -1;

        if (ctx != nullptr && glXMakeCurrent (dpy, win, ctx) && gl::load (&loadGL) && editor.initGL())
        {
            if (auto swap = reinterpret_cast<SwapIntervalEXTFn> (loadGL ("glXSwapIntervalEXT")))
                swap (dpy, win, 1);

            using clock = std::chrono::steady_clock;
            const auto t0 = clock::now();
            auto next = t0;
            while (running.load())
            {
                while (XPending (dpy) > 0)
                {
                    XEvent ev;
                    XNextEvent (dpy, &ev);
                    handle (dpy, ev);
                }
                if (reqW.load() != curW || reqH.load() != curH)
                {
                    curW = reqW.load(); curH = reqH.load();
                    XResizeWindow (dpy, win, (unsigned) std::lround (curW * scale), (unsigned) std::lround (curH * scale));
                }
                if (const int fr = focusRequest.exchange (0))
                    XSetInputFocus (dpy, fr == 1 ? win : (Window) parentWindow, RevertToParent, CurrentTime);
                const int cur = (int) editor.cursor();
                if (cur != currentCursor && cur >= 0 && cur < 5) { XDefineCursor (dpy, win, cursors[cur]); currentCursor = cur; }

                const double now = std::chrono::duration<double> (clock::now() - t0).count();
                if (editor.frame (now))
                    glXSwapBuffers (dpy, win);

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
            editor.shutdownGL();
        }

        glXMakeCurrent (dpy, None, nullptr);
        if (ctx != nullptr) glXDestroyContext (dpy, ctx);
        for (auto c : cursors) XFreeCursor (dpy, c);
        XDestroyWindow (dpy, win);
        XFreeColormap (dpy, swa.colormap);
        XCloseDisplay (dpy);
    }

    SpiralCore& core;
    ViewHost& host;
    ui::Editor editor;
    unsigned long parentWindow;
    std::thread renderThread;
    std::atomic<bool> running { false };
    std::atomic<int> reqW { 0 }, reqH { 0 }, focusRequest { 0 };
    std::mutex wakeLock, pendingLock;
    std::condition_variable wake;
    std::deque<ui::UiCommand> pending;
    float scale = 1.0f;
    Time lastClick = 0;
    float lastClickX = 0, lastClickY = 0;
};
} // namespace

std::unique_ptr<PlatformView> PlatformView::create (void* parent, SpiralCore& core, ViewHost& host, int w, int h, float scaleHint)
{
    return std::make_unique<PlatformViewX11> ((unsigned long) reinterpret_cast<uintptr_t> (parent), core, host, w, h, scaleHint);
}
} // namespace ms
#endif
