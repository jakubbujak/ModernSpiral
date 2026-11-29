// Windows: child HWND + WGL OpenGL 3.3 core context driven by a dedicated render thread.
// The host's UI thread only runs the window procedure (input -> Editor queue, UiCommands -> host).
#if defined(_WIN32)

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <windowsx.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <deque>
#include <mutex>
#include <thread>

#include "PlatformView.h"

namespace ms
{
namespace
{
constexpr UINT WM_DRAIN = WM_APP + 0x4D53;

// WGL extension constants.
constexpr int WGL_CONTEXT_MAJOR_VERSION_ARB = 0x2091, WGL_CONTEXT_MINOR_VERSION_ARB = 0x2092,
              WGL_CONTEXT_PROFILE_MASK_ARB = 0x9126, WGL_CONTEXT_CORE_PROFILE_BIT_ARB = 0x0001,
              WGL_CONTEXT_FLAGS_ARB = 0x2094;
using CreateContextAttribsFn = HGLRC (WINAPI*) (HDC, HGLRC, const int*);
using SwapIntervalFn = BOOL (WINAPI*) (int);

HMODULE thisModule()
{
    HMODULE m = nullptr;
    GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                        reinterpret_cast<LPCWSTR> (&thisModule), &m);
    return m;
}

HMODULE openGLModule()
{
    static HMODULE m = LoadLibraryW (L"opengl32.dll");
    return m;
}

void* loadGL (const char* name)
{
    void* p = reinterpret_cast<void*> (wglGetProcAddress (name));
    const auto v = reinterpret_cast<intptr_t> (p);
    if (p == nullptr || v == 1 || v == 2 || v == 3 || v == -1)
        p = reinterpret_cast<void*> (GetProcAddress (openGLModule(), name));
    return p;
}

float dpiScaleFor (HWND hwnd)
{
    using GetDpiForWindowFn = UINT (WINAPI*) (HWND);
    static auto fn = reinterpret_cast<GetDpiForWindowFn> (GetProcAddress (GetModuleHandleW (L"user32.dll"), "GetDpiForWindow"));
    if (fn != nullptr && hwnd != nullptr)
        if (const UINT dpi = fn (hwnd)) return (float) dpi / 96.0f;
    HDC dc = GetDC (nullptr);
    const int dpi = GetDeviceCaps (dc, LOGPIXELSX);
    ReleaseDC (nullptr, dc);
    return dpi > 0 ? (float) dpi / 96.0f : 1.0f;
}

const wchar_t* className()
{
    static wchar_t name[64] = {};
    if (name[0] == 0)
        swprintf_s (name, L"ModernSpiralView_%p", (void*) &className);   // unique per loaded module
    return name;
}

std::atomic<int> classRefs { 0 };

class PlatformViewWin32 final : public PlatformView
{
public:
    PlatformViewWin32 (HWND parent, SpiralCore& c, ViewHost& h, int w, int lh, float hint)
        : core (c), host (h), editor (c)
    {
        registerClass();
        logicalW = w;
        logicalH = lh;
        scaleHint = hint;
        hwnd = CreateWindowExW (0, className(), L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
                                0, 0, 10, 10, parent, nullptr, thisModule(), this);
        scale = hint > 0.0f ? hint : dpiScaleFor (hwnd);
        applySize();
        core.setEditorOpen (true);
        running = true;
        renderThread = std::thread ([this] { renderLoop(); });
    }

    ~PlatformViewWin32() override
    {
        running = false;
        if (renderThread.joinable())
            renderThread.join();
        core.setEditorOpen (false);
        if (hwnd != nullptr)
        {
            SetWindowLongPtrW (hwnd, GWLP_USERDATA, 0);
            DestroyWindow (hwnd);
        }
        if (--classRefs == 0)
            UnregisterClassW (className(), thisModule());
        CloseHandle (wake);
    }

    void setLogicalSize (int w, int h) override
    {
        logicalW = w;
        logicalH = h;
        applySize();
    }

    void setScaleHint (float s) override
    {
        scaleHint = s;
        if (s > 0.0f) { scale = s; applySize(); }
    }

    float getScale() const override { return scale; }

    bool forwardKey (uint32_t codepoint, ui::Key key) override
    {
        if (! editor.wantsKeyboard()) return false;
        ui::InputEvent e;
        e.type = key != ui::Key::NoKey ? ui::InputEvent::KeyDown : ui::InputEvent::Char;
        e.key = key;
        e.codepoint = codepoint;
        editor.pushEvent (e);
        SetEvent (wake);
        return true;
    }

private:
    static void registerClass()
    {
        if (classRefs++ > 0) return;
        WNDCLASSEXW wc {};
        wc.cbSize = sizeof wc;
        wc.style = CS_OWNDC | CS_DBLCLKS;
        wc.lpfnWndProc = &PlatformViewWin32::wndProc;
        wc.hInstance = thisModule();
        wc.hCursor = LoadCursorW (nullptr, IDC_ARROW);
        wc.lpszClassName = className();
        RegisterClassExW (&wc);
    }

    void applySize()
    {
        const int pw = (int) std::lround (logicalW * scale), ph = (int) std::lround (logicalH * scale);
        if (hwnd != nullptr)
            SetWindowPos (hwnd, nullptr, 0, 0, pw, ph, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOMOVE);
        editor.setSize (logicalW, logicalH, scale);
    }

    // ---------------------------------------------------------------- render thread
    void renderLoop()
    {
        HDC dc = GetDC (hwnd);
        PIXELFORMATDESCRIPTOR pfd {};
        pfd.nSize = sizeof pfd;
        pfd.nVersion = 1;
        pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
        pfd.iPixelType = PFD_TYPE_RGBA;
        pfd.cColorBits = 32;
        pfd.cAlphaBits = 8;
        pfd.iLayerType = PFD_MAIN_PLANE;
        const int pf = ChoosePixelFormat (dc, &pfd);
        SetPixelFormat (dc, pf, &pfd);

        HGLRC legacy = wglCreateContext (dc);
        HGLRC ctx = nullptr;
        if (legacy != nullptr && wglMakeCurrent (dc, legacy))
        {
            auto createAttribs = reinterpret_cast<CreateContextAttribsFn> (wglGetProcAddress ("wglCreateContextAttribsARB"));
            if (createAttribs != nullptr)
            {
                const int attribs[] = { WGL_CONTEXT_MAJOR_VERSION_ARB, 3, WGL_CONTEXT_MINOR_VERSION_ARB, 3,
                                        WGL_CONTEXT_PROFILE_MASK_ARB, WGL_CONTEXT_CORE_PROFILE_BIT_ARB, 0 };
                ctx = createAttribs (dc, nullptr, attribs);
            }
            wglMakeCurrent (nullptr, nullptr);
            wglDeleteContext (legacy);
        }

        if (ctx != nullptr && wglMakeCurrent (dc, ctx) && gl::load (&loadGL) && editor.initGL())
        {
            if (auto swapInterval = reinterpret_cast<SwapIntervalFn> (wglGetProcAddress ("wglSwapIntervalEXT")))
                swapInterval (1);

            using clock = std::chrono::steady_clock;
            const auto t0 = clock::now();
            auto nextFrame = t0;
            while (running.load())
            {
                const double now = std::chrono::duration<double> (clock::now() - t0).count();
                // Hidden or minimised (closed mixer slot, other window on top in a tab): no work.
                const HWND root = GetAncestor (hwnd, GA_ROOT);
                if (! IsWindowVisible (hwnd) || (root != nullptr && IsIconic (root)))
                {
                    drainIfNeeded();
                    WaitForSingleObject (wake, 100);
                    nextFrame = clock::now();
                    continue;
                }
                if (editor.frame (now))
                    SwapBuffers (dc);

                drainIfNeeded();

                // ~60 Hz pacing; input wakes the loop early through the event below.
                nextFrame += std::chrono::microseconds (16667);
                const auto n = clock::now();
                if (nextFrame < n) nextFrame = n;
                const auto waitMs = (DWORD) std::chrono::duration_cast<std::chrono::milliseconds> (nextFrame - n).count();
                WaitForSingleObject (wake, waitMs);
            }
            editor.shutdownGL();
        }

        wglMakeCurrent (nullptr, nullptr);
        if (ctx != nullptr) wglDeleteContext (ctx);
        ReleaseDC (hwnd, dc);
    }

    void drainIfNeeded()
    {
        // Tell the UI thread there are commands; it executes them in WM_DRAIN.
        ui::UiCommand c;
        bool any = false;
        while (editor.popCommand (c)) { pending.push (c); any = true; }
        if (any) PostMessageW (hwnd, WM_DRAIN, 0, 0);
    }

    // ---------------------------------------------------------------- UI thread
    struct PendingQueue
    {
        std::mutex m;
        std::deque<ui::UiCommand> q;
        void push (const ui::UiCommand& c) { std::lock_guard<std::mutex> g (m); q.push_back (c); }
        bool pop (ui::UiCommand& c) { std::lock_guard<std::mutex> g (m); if (q.empty()) return false; c = q.front(); q.pop_front(); return true; }
    } pending;

    void drain()
    {
        savePending = false;
        ui::UiCommand c;
        while (pending.pop (c))
        {
            switch (c.type)
            {
                case ui::UiCommand::BeginEdit: host.beginEdit (c.id); break;
                case ui::UiCommand::PerformEdit: host.performEdit (c.id, c.plain); break;
                case ui::UiCommand::EndEdit: host.endEdit (c.id); break;
                case ui::UiCommand::Resize:
                    if (host.requestResize (c.width, c.height))
                        setLogicalSize (c.width, c.height);
                    break;
                case ui::UiCommand::Focus:
                    previousFocus = SetFocus (hwnd);
                    break;
                case ui::UiCommand::Unfocus:
                    if (GetFocus() == hwnd)
                        SetFocus (previousFocus != nullptr && IsWindow (previousFocus) ? previousFocus : GetParent (hwnd));
                    previousFocus = nullptr;
                    break;
                case ui::UiCommand::SavePrefs:
                    savePending = true;
                    break;
            }
        }
        if (savePending)
            core.savePreferences();
    }

    void sendInput (ui::InputEvent::Type t, LPARAM lp, WPARAM wp, float wheel = 0.0f, bool dbl = false, bool screenCoords = false)
    {
        POINT pt { GET_X_LPARAM (lp), GET_Y_LPARAM (lp) };
        if (screenCoords) ScreenToClient (hwnd, &pt);
        ui::InputEvent e;
        e.type = t;
        e.x = (float) pt.x / scale;
        e.y = (float) pt.y / scale;
        e.wheel = wheel;
        e.doubleClick = dbl;
        e.shift = (GET_KEYSTATE_WPARAM (wp) & MK_SHIFT) != 0;
        e.ctrl = (GET_KEYSTATE_WPARAM (wp) & MK_CONTROL) != 0;
        editor.pushEvent (e);
        SetEvent (wake);
    }

    LRESULT handleMessage (UINT msg, WPARAM wp, LPARAM lp)
    {
        switch (msg)
        {
            case WM_MOUSEMOVE:
                if (! tracking)
                {
                    TRACKMOUSEEVENT tme { sizeof tme, TME_LEAVE, hwnd, 0 };
                    TrackMouseEvent (&tme);
                    tracking = true;
                }
                sendInput (ui::InputEvent::Move, lp, wp);
                return 0;
            case WM_LBUTTONDOWN:
                SetCapture (hwnd);
                sendInput (ui::InputEvent::Down, lp, wp);
                return 0;
            case WM_LBUTTONDBLCLK:
                SetCapture (hwnd);
                sendInput (ui::InputEvent::Down, lp, wp, 0.0f, true);
                return 0;
            case WM_LBUTTONUP:
                ReleaseCapture();
                sendInput (ui::InputEvent::Up, lp, wp);
                return 0;
            case WM_MOUSEWHEEL:
                sendInput (ui::InputEvent::Wheel, lp, wp, (float) GET_WHEEL_DELTA_WPARAM (wp) / (float) WHEEL_DELTA, false, true);
                return 0;
            case WM_MOUSELEAVE:
            {
                tracking = false;
                ui::InputEvent e;
                e.type = ui::InputEvent::Leave;
                e.x = e.y = -1000.0f;
                editor.pushEvent (e);
                SetEvent (wake);
                return 0;
            }
            case WM_SETCURSOR:
                if (LOWORD (lp) == HTCLIENT)
                {
                    LPCWSTR id = IDC_ARROW;
                    switch (editor.cursor())
                    {
                        case ui::Cursor::Hand: id = IDC_HAND; break;
                        case ui::Cursor::ResizeNWSE: id = IDC_SIZENWSE; break;
                        case ui::Cursor::Grab: id = IDC_SIZEALL; break;
                        case ui::Cursor::Text: id = IDC_IBEAM; break;
                        default: break;
                    }
                    SetCursor (LoadCursorW (nullptr, id));
                    return TRUE;
                }
                break;
            case WM_DRAIN:
                drain();
                return 0;
            case WM_GETDLGCODE:
                return DLGC_WANTALLKEYS | DLGC_WANTCHARS;
            case WM_CHAR:
                if (editor.wantsKeyboard())
                {
                    ui::InputEvent e;
                    e.type = ui::InputEvent::Char;
                    e.codepoint = (uint32_t) wp;
                    editor.pushEvent (e);
                    SetEvent (wake);
                    return 0;
                }
                break;
            case WM_KEYDOWN:
                if (editor.wantsKeyboard())
                {
                    ui::Key k = ui::Key::NoKey;
                    switch (wp)
                    {
                        case VK_RETURN: k = ui::Key::Enter; break;
                        case VK_ESCAPE: k = ui::Key::Escape; break;
                        case VK_BACK:   k = ui::Key::Backspace; break;
                        case VK_DELETE: k = ui::Key::Delete; break;
                        case VK_LEFT:   k = ui::Key::Left; break;
                        case VK_RIGHT:  k = ui::Key::Right; break;
                        case VK_TAB:    k = ui::Key::Tab; break;
                        default: break;
                    }
                    if (k != ui::Key::NoKey)
                    {
                        ui::InputEvent e;
                        e.type = ui::InputEvent::KeyDown;
                        e.key = k;
                        editor.pushEvent (e);
                        SetEvent (wake);
                    }
                    return 0;   // swallow keys while typing a value
                }
                break;
            case WM_SIZE:
                return 0;
            case WM_ERASEBKGND:
                return 1;
            case WM_PAINT:
                ValidateRect (hwnd, nullptr);
                return 0;
            case 0x02E3: // WM_DPICHANGED_AFTERPARENT
                if (scaleHint <= 0.0f) { scale = dpiScaleFor (hwnd); applySize(); }
                return 0;
            default:
                break;
        }
        return DefWindowProcW (hwnd, msg, wp, lp);
    }

    static LRESULT CALLBACK wndProc (HWND h, UINT msg, WPARAM wp, LPARAM lp)
    {
        if (msg == WM_NCCREATE)
        {
            auto* cs = reinterpret_cast<CREATESTRUCTW*> (lp);
            auto* self = static_cast<PlatformViewWin32*> (cs->lpCreateParams);
            self->hwnd = h;
            SetWindowLongPtrW (h, GWLP_USERDATA, reinterpret_cast<LONG_PTR> (self));
        }
        if (auto* self = reinterpret_cast<PlatformViewWin32*> (GetWindowLongPtrW (h, GWLP_USERDATA)))
            return self->handleMessage (msg, wp, lp);
        return DefWindowProcW (h, msg, wp, lp);
    }

    SpiralCore& core;
    ViewHost& host;
    ui::Editor editor;
    HWND hwnd = nullptr;
    HANDLE wake = CreateEventW (nullptr, FALSE, FALSE, nullptr);
    std::thread renderThread;
    std::atomic<bool> running { false };
    bool tracking = false, savePending = false;
    HWND previousFocus = nullptr;
    int logicalW = 0, logicalH = 0;
    float scale = 1.0f, scaleHint = 0.0f;
};
} // namespace

std::unique_ptr<PlatformView> PlatformView::create (void* parent, SpiralCore& core, ViewHost& host, int w, int h, float scaleHint)
{
    return std::make_unique<PlatformViewWin32> (static_cast<HWND> (parent), core, host, w, h, scaleHint);
}
} // namespace ms

#endif
