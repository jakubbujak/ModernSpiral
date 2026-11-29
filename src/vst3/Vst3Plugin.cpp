// VST3 format wrapper (Steinberg VST3 SDK, MIT). Single component: processor + controller.
#include "public.sdk/source/common/pluginview.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "public.sdk/source/vst/vstsinglecomponenteffect.h"
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/gui/iplugviewcontentscalesupport.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/vsttypes.h"
#include "pluginterfaces/vst/vstspeaker.h"
#include "pluginterfaces/base/keycodes.h"

#include <cmath>
#include <functional>
#include <string>

#include "../core/SpiralCore.h"
#include "../platform/PlatformView.h"

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace
{
std::u16string u16 (const char* s)
{
    std::u16string r;
    while (s && *s) r.push_back ((char16_t) (unsigned char) *s++);
    return r;
}

class SpiralParameter final : public Parameter
{
public:
    explicit SpiralParameter (uint32_t id)
        : Parameter (reinterpret_cast<const TChar*> (u16 (ms::kParams[id].name).c_str()), id,
                     reinterpret_cast<const TChar*> (u16 (ms::kParams[id].unit).c_str()),
                     ms::toNorm (id, ms::kParams[id].def), ms::kParams[id].steps,
                     ms::kParams[id].automatable ? ParameterInfo::kCanAutomate : 0),
          pid (id)
    {
        if (ms::kParams[id].steps > 0)
            info.flags |= ParameterInfo::kIsList;
    }

    void toString (ParamValue norm, String128 out) const override
    {
        const std::string t = ms::toText (pid, ms::toPlain (pid, norm));
        size_t i = 0;
        for (; i < t.size() && i < 127; ++i) out[i] = (TChar) (unsigned char) t[i];
        out[i] = 0;
    }

    bool fromString (const TChar* s, ParamValue& norm) const override
    {
        std::string a;
        for (int i = 0; s && s[i] && i < 127; ++i) a.push_back ((char) (s[i] < 128 ? s[i] : '?'));
        double plain = 0.0;
        if (! ms::fromText (pid, a.c_str(), plain)) return false;
        norm = ms::toNorm (pid, plain);
        return true;
    }

    ParamValue toPlain (ParamValue n) const override       { return ms::toPlain (pid, n); }
    ParamValue toNormalized (ParamValue p) const override  { return ms::toNorm (pid, p); }

private:
    uint32_t pid;
};

class SpiralVst3;

#if SMTG_OS_LINUX
// Linux hosts drive plug-in timers through IRunLoop; used to run UI commands on the UI thread.
class TimerHandler final : public FObject, public Linux::ITimerHandler
{
public:
    explicit TimerHandler (std::function<void()> f) : fn (std::move (f)) {}
    void PLUGIN_API onTimer() override { if (fn) fn(); }
    OBJ_METHODS (TimerHandler, FObject)
    DEFINE_INTERFACES
        DEF_INTERFACE (Linux::ITimerHandler)
    END_DEFINE_INTERFACES (FObject)
    REFCOUNT_METHODS (FObject)
private:
    std::function<void()> fn;
};
#endif

ms::ui::Key mapVstKey (int16 keyMsg)
{
    switch (keyMsg)
    {
        case KEY_RETURN: case KEY_ENTER: return ms::ui::Key::Enter;
        case KEY_ESCAPE: return ms::ui::Key::Escape;
        case KEY_BACK: return ms::ui::Key::Backspace;
        case KEY_DELETE: return ms::ui::Key::Delete;
        case KEY_LEFT: return ms::ui::Key::Left;
        case KEY_RIGHT: return ms::ui::Key::Right;
        case KEY_TAB: return ms::ui::Key::Tab;
        default: return ms::ui::Key::NoKey;
    }
}

// ----------------------------------------------------------------------------------------
class SpiralView final : public CPluginView, public IPlugViewContentScaleSupport, public ms::ViewHost
{
public:
    SpiralView (SpiralVst3& p, ms::SpiralCore& c);

    tresult PLUGIN_API isPlatformTypeSupported (FIDString type) override
    {
        if (type == nullptr) return kResultFalse;
#if defined(_WIN32)
        return FIDStringsEqual (type, kPlatformTypeHWND) ? kResultTrue : kResultFalse;
#elif defined(__APPLE__)
        return FIDStringsEqual (type, kPlatformTypeNSView) ? kResultTrue : kResultFalse;
#else
        return FIDStringsEqual (type, kPlatformTypeX11EmbedWindowID) ? kResultTrue : kResultFalse;
#endif
    }

    tresult PLUGIN_API onKeyDown (char16 key, int16 keyMsg, int16 modifiers) override
    {
        (void) modifiers;
        if (! view) return kResultFalse;
        const auto k = mapVstKey (keyMsg);
        const uint32_t cp = k == ms::ui::Key::NoKey ? (uint32_t) key : 0u;
        if (k == ms::ui::Key::NoKey && cp == 0) return kResultFalse;
        return view->forwardKey (cp, k) ? kResultTrue : kResultFalse;
    }

    tresult PLUGIN_API attached (void* parent, FIDString type) override
    {
        if (isPlatformTypeSupported (type) != kResultTrue)
            return kResultFalse;
        view = ms::PlatformView::create (parent, core, *this, core.uiWidth.load(), core.uiHeight.load(), contentScale);
        if (! view)
            return kResultFalse;
        if (contentScale <= 0.0f)
            sizeScale = view->getScale();
        updateRect();
#if SMTG_OS_LINUX
        if (plugFrame)
        {
            Linux::IRunLoop* loop = nullptr;
            if (plugFrame->queryInterface (Linux::IRunLoop::iid, (void**) &loop) == kResultTrue && loop != nullptr)
            {
                runLoop = owned (loop);
                timer = owned (new TimerHandler ([this] { if (view) view->idle(); }));
                runLoop->registerTimer (timer, 16);
            }
        }
#endif
        return CPluginView::attached (parent, type);
    }

    tresult PLUGIN_API removed() override
    {
#if SMTG_OS_LINUX
        if (runLoop && timer) runLoop->unregisterTimer (timer);
        timer = nullptr;
        runLoop = nullptr;
#endif
        view.reset();
        return CPluginView::removed();
    }

    tresult PLUGIN_API onSize (ViewRect* r) override
    {
        if (r == nullptr) return kInvalidArgument;
        CPluginView::onSize (r);
        int w = (int) std::lround (r->getWidth() / sizeScale), h = (int) std::lround (r->getHeight() / sizeScale);
        ms::ui::Editor::constrain (w, h);
        core.uiWidth.store (w);
        core.uiHeight.store (h);
        if (view) view->setLogicalSize (w, h);
        return kResultTrue;
    }

    tresult PLUGIN_API getSize (ViewRect* r) override
    {
        if (r == nullptr) return kInvalidArgument;
        updateRect();
        *r = rect;
        return kResultTrue;
    }

    tresult PLUGIN_API canResize() override { return kResultTrue; }

    tresult PLUGIN_API checkSizeConstraint (ViewRect* r) override
    {
        if (r == nullptr) return kInvalidArgument;
        int w = (int) std::lround (r->getWidth() / sizeScale), h = (int) std::lround (r->getHeight() / sizeScale);
        ms::ui::Editor::constrain (w, h);
        r->right = r->left + (int32) std::lround (w * sizeScale);
        r->bottom = r->top + (int32) std::lround (h * sizeScale);
        return kResultTrue;
    }

    tresult PLUGIN_API setContentScaleFactor (ScaleFactor f) override
    {
#if defined(__APPLE__)
        (void) f;   // macOS sizes are in points
#else
        if (f > 0.0f)
        {
            contentScale = f;
            sizeScale = f;
            if (view) view->setScaleHint (f);
            updateRect();
        }
#endif
        return kResultTrue;
    }

    // ms::ViewHost (UI thread)
    void beginEdit (uint32_t id) override;
    void performEdit (uint32_t id, double plain) override;
    void endEdit (uint32_t id) override;
    bool requestResize (int w, int h) override
    {
        if (! plugFrame) return false;
        ViewRect r (0, 0, (int32) std::lround (w * sizeScale), (int32) std::lround (h * sizeScale));
        core.uiWidth.store (w);
        core.uiHeight.store (h);
        return plugFrame->resizeView (this, &r) == kResultTrue;
    }

    OBJ_METHODS (SpiralView, CPluginView)
    DEFINE_INTERFACES
        DEF_INTERFACE (IPlugViewContentScaleSupport)
    END_DEFINE_INTERFACES (CPluginView)
    REFCOUNT_METHODS (CPluginView)

private:
    void updateRect()
    {
        rect = ViewRect (0, 0, (int32) std::lround (core.uiWidth.load() * sizeScale),
                         (int32) std::lround (core.uiHeight.load() * sizeScale));
    }

    SpiralVst3& plugin;
    ms::SpiralCore& core;
    std::unique_ptr<ms::PlatformView> view;
#if SMTG_OS_LINUX
    IPtr<Linux::IRunLoop> runLoop;
    IPtr<TimerHandler> timer;
#endif
    float contentScale = 0.0f;   // 0 = not provided by the host
    float sizeScale = 1.0f;      // physical px per logical px used for ViewRect sizes
};

// ----------------------------------------------------------------------------------------
class SpiralVst3 final : public SingleComponentEffect
{
public:
    static FUnknown* createInstance (void*) { return (IAudioProcessor*) new SpiralVst3(); }

    tresult PLUGIN_API initialize (FUnknown* context) override
    {
        const tresult res = SingleComponentEffect::initialize (context);
        if (res != kResultOk) return res;
        addAudioInput (STR16 ("Input"), SpeakerArr::kStereo);
        addAudioOutput (STR16 ("Output"), SpeakerArr::kStereo);
        for (uint32_t i = 0; i < ms::kNumParams; ++i)
        {
            parameters.addParameter (new SpiralParameter (i));
            EditControllerEx1::setParamNormalized (i, core.params.getNorm (i));   // user preferences
        }
        return kResultOk;
    }

    tresult PLUGIN_API setBusArrangements (SpeakerArrangement* in, int32 numIns, SpeakerArrangement* out, int32 numOuts) override
    {
        // Pass-through needs identical input and output layouts.
        if (numIns == 1 && numOuts == 1 && in[0] == out[0] && SpeakerArr::getChannelCount (in[0]) >= 1)
            return SingleComponentEffect::setBusArrangements (in, numIns, out, numOuts);
        return kResultFalse;
    }

    tresult PLUGIN_API canProcessSampleSize (int32 s) override
    {
        return (s == kSample32 || s == kSample64) ? kResultTrue : kResultFalse;
    }

    tresult PLUGIN_API setupProcessing (ProcessSetup& setup) override
    {
        core.setSampleRate (setup.sampleRate);
        return SingleComponentEffect::setupProcessing (setup);
    }

    tresult PLUGIN_API setProcessing (TBool) override { return kResultOk; }

    tresult PLUGIN_API process (ProcessData& d) override
    {
        if (auto* changes = d.inputParameterChanges)
        {
            const int32 n = changes->getParameterCount();
            for (int32 i = 0; i < n; ++i)
            {
                IParamValueQueue* q = changes->getParameterData (i);
                if (q == nullptr || q->getParameterId() >= ms::kNumParams) continue;
                const int32 points = q->getPointCount();
                ParamValue v = 0;
                int32 offset = 0;
                if (points > 0 && q->getPoint (points - 1, offset, v) == kResultTrue)
                    core.params.setNorm (q->getParameterId(), v);
            }
        }

        if (d.numInputs < 1 || d.numOutputs < 1 || d.numSamples <= 0)
            return kResultOk;

        AudioBusBuffers& in = d.inputs[0];
        AudioBusBuffers& out = d.outputs[0];
        if (d.symbolicSampleSize == kSample64)
            core.process (in.channelBuffers64, out.channelBuffers64, in.numChannels, out.numChannels, d.numSamples);
        else
            core.process (in.channelBuffers32, out.channelBuffers32, in.numChannels, out.numChannels, d.numSamples);
        out.silenceFlags = in.silenceFlags;
        return kResultOk;
    }

    tresult PLUGIN_API setState (IBStream* state) override
    {
        if (state == nullptr) return kInvalidArgument;
        std::string data;
        char buf[512];
        int32 got = 0;
        while (state->read (buf, (int32) sizeof buf, &got) == kResultOk && got > 0)
        {
            data.append (buf, (size_t) got);
            if (data.size() > 65536) break;
        }
        if (! core.loadState (data.data(), data.size()))
            return kResultFalse;
        for (uint32_t i = 0; i < ms::kNumParams; ++i)
            EditControllerEx1::setParamNormalized (i, core.params.getNorm (i));
        return kResultOk;
    }

    tresult PLUGIN_API getState (IBStream* state) override
    {
        if (state == nullptr) return kInvalidArgument;
        const std::string s = core.saveState();
        int32 written = 0;
        return state->write ((void*) s.data(), (int32) s.size(), &written);
    }

    tresult PLUGIN_API setParamNormalized (ParamID id, ParamValue v) override
    {
        if (id < ms::kNumParams)
            core.params.setNorm (id, v);
        return SingleComponentEffect::setParamNormalized (id, v);
    }

    IPlugView* PLUGIN_API createView (FIDString name) override
    {
        if (name != nullptr && FIDStringsEqual (name, ViewType::kEditor))
            return new SpiralView (*this, core);
        return nullptr;
    }

    // Called by SpiralView on the UI thread.
    void uiBegin (uint32_t id) { beginEdit (id); }
    void uiPerform (uint32_t id, double plain)
    {
        const double n = ms::toNorm (id, plain);
        EditControllerEx1::setParamNormalized (id, n);
        performEdit (id, n);
    }
    void uiEnd (uint32_t id) { endEdit (id); }
    ms::SpiralCore& getCore() { return core; }

private:
    ms::SpiralCore core;
};

SpiralView::SpiralView (SpiralVst3& p, ms::SpiralCore& c) : CPluginView (nullptr), plugin (p), core (c)
{
    updateRect();
}
void SpiralView::beginEdit (uint32_t id) { plugin.uiBegin (id); }
void SpiralView::performEdit (uint32_t id, double plain) { plugin.uiPerform (id, plain); }
void SpiralView::endEdit (uint32_t id) { plugin.uiEnd (id); }

const FUID kSpiralUID (0x4D53504C, 0x52A64C1E, 0x9B3E7F21, 0x5D0C8A11);
} // namespace

BEGIN_FACTORY_DEF ("ModernSpiral", "https://github.com/jakubbujak/ModernSpiral", "")

DEF_CLASS2 (INLINE_UID_FROM_FUID (kSpiralUID), PClassInfo::kManyInstances, kVstAudioEffectClass, "Modern Spiral",
            0, "Fx|Analyzer", "2.0.0", kVstVersionString, SpiralVst3::createInstance)

END_FACTORY
