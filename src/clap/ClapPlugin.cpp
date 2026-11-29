// CLAP format wrapper (header-only CLAP SDK, MIT).
#include <clap/clap.h>

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <string>

#include "../core/SpiralCore.h"
#include "../platform/PlatformView.h"

namespace
{
const char* const kFeatures[] = { CLAP_PLUGIN_FEATURE_AUDIO_EFFECT, CLAP_PLUGIN_FEATURE_ANALYZER, CLAP_PLUGIN_FEATURE_STEREO, nullptr };

const clap_plugin_descriptor kDescriptor = {
    CLAP_VERSION_INIT, "com.modernspiral.spiral", "Modern Spiral", "ModernSpiral",
    "https://github.com/jakubbujak/ModernSpiral", "", "", "2.0.0",
    "Pitch spiral spectrum analyser (bit-exact pass-through)", kFeatures
};

#if defined(_WIN32)
const char* const kGuiApi = CLAP_WINDOW_API_WIN32;
#elif defined(__APPLE__)
const char* const kGuiApi = CLAP_WINDOW_API_COCOA;
#else
const char* const kGuiApi = CLAP_WINDOW_API_X11;
#endif

struct ParamEvent { uint32_t id; double plain; int kind; };   // 0 begin, 1 value, 2 end

class ClapSpiral final : public ms::ViewHost
{
public:
    explicit ClapSpiral (const clap_host* h) : host (h)
    {
        plugin.desc = &kDescriptor;
        plugin.plugin_data = this;
        plugin.init = [] (const clap_plugin* p) { return self (p)->init(); };
        plugin.destroy = [] (const clap_plugin* p) { delete self (p); };
        plugin.activate = [] (const clap_plugin* p, double sr, uint32_t, uint32_t) { self (p)->core.setSampleRate (sr); return true; };
        plugin.deactivate = [] (const clap_plugin*) {};
        plugin.start_processing = [] (const clap_plugin*) { return true; };
        plugin.stop_processing = [] (const clap_plugin*) {};
        plugin.reset = [] (const clap_plugin*) {};
        plugin.process = [] (const clap_plugin* p, const clap_process* pr) { return self (p)->process (pr); };
        plugin.get_extension = [] (const clap_plugin* p, const char* id) { return self (p)->extension (id); };
        plugin.on_main_thread = [] (const clap_plugin*) {};
    }

    clap_plugin plugin {};

private:
    static ClapSpiral* self (const clap_plugin* p) { return static_cast<ClapSpiral*> (p->plugin_data); }

    bool init()
    {
        hostParams = static_cast<const clap_host_params*> (host->get_extension (host, CLAP_EXT_PARAMS));
        hostGui = static_cast<const clap_host_gui*> (host->get_extension (host, CLAP_EXT_GUI));
        hostTimer = static_cast<const clap_host_timer_support*> (host->get_extension (host, CLAP_EXT_TIMER_SUPPORT));
        return true;
    }

    // ------------------------------------------------------------------ audio
    void applyInEvents (const clap_input_events* in)
    {
        if (in == nullptr) return;
        const uint32_t n = in->size (in);
        for (uint32_t i = 0; i < n; ++i)
        {
            const clap_event_header* h = in->get (in, i);
            if (h != nullptr && h->space_id == CLAP_CORE_EVENT_SPACE_ID && h->type == CLAP_EVENT_PARAM_VALUE)
            {
                const auto* ev = reinterpret_cast<const clap_event_param_value*> (h);
                if (ev->param_id < ms::kNumParams)
                    core.params.set (ev->param_id, ev->value);
            }
        }
    }

    void flushOutEvents (const clap_output_events* out)
    {
        if (out == nullptr) return;
        std::deque<ParamEvent> local;
        {
            std::lock_guard<std::mutex> g (lock);
            local.swap (pendingOut);
        }
        for (const auto& e : local)
        {
            if (e.kind == 1)
            {
                clap_event_param_value ev {};
                ev.header = { sizeof ev, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 };
                ev.param_id = e.id;
                ev.cookie = nullptr;
                ev.note_id = -1; ev.port_index = -1; ev.channel = -1; ev.key = -1;
                ev.value = e.plain;
                out->try_push (out, &ev.header);
            }
            else
            {
                clap_event_param_gesture ev {};
                ev.header = { sizeof ev, 0, CLAP_CORE_EVENT_SPACE_ID,
                              (uint16_t) (e.kind == 0 ? CLAP_EVENT_PARAM_GESTURE_BEGIN : CLAP_EVENT_PARAM_GESTURE_END), 0 };
                ev.param_id = e.id;
                out->try_push (out, &ev.header);
            }
        }
    }

    clap_process_status process (const clap_process* pr)
    {
        applyInEvents (pr->in_events);
        flushOutEvents (pr->out_events);

        if (pr->audio_inputs_count < 1 || pr->audio_outputs_count < 1 || pr->frames_count == 0)
            return CLAP_PROCESS_CONTINUE;

        const clap_audio_buffer& in = pr->audio_inputs[0];
        const clap_audio_buffer& out = pr->audio_outputs[0];
        const int n = (int) pr->frames_count;
        if (in.data64 != nullptr && out.data64 != nullptr)
            core.process (in.data64, out.data64, (int) in.channel_count, (int) out.channel_count, n);
        else if (in.data32 != nullptr && out.data32 != nullptr)
            core.process (in.data32, out.data32, (int) in.channel_count, (int) out.channel_count, n);
        return CLAP_PROCESS_CONTINUE;
    }

    // ------------------------------------------------------------------ extensions
    const void* extension (const char* id)
    {
        if (! std::strcmp (id, CLAP_EXT_AUDIO_PORTS)) return &audioPorts;
        if (! std::strcmp (id, CLAP_EXT_PARAMS)) return &params;
        if (! std::strcmp (id, CLAP_EXT_STATE)) return &state;
        if (! std::strcmp (id, CLAP_EXT_LATENCY)) return &latency;
        if (! std::strcmp (id, CLAP_EXT_GUI)) return &gui;
        if (! std::strcmp (id, CLAP_EXT_TIMER_SUPPORT)) return &timerSupport;
        return nullptr;
    }

    static const clap_plugin_audio_ports audioPorts;
    static const clap_plugin_params params;
    static const clap_plugin_state state;
    static const clap_plugin_latency latency;
    static const clap_plugin_gui gui;
    static const clap_plugin_timer_support timerSupport;

public:
    // ------------------------------------------------------------------ ms::ViewHost (main thread)
    void beginEdit (uint32_t id) override { queue ({ id, 0.0, 0 }); }
    void performEdit (uint32_t id, double plain) override { queue ({ id, plain, 1 }); }
    void endEdit (uint32_t id) override { queue ({ id, 0.0, 2 }); }
    bool requestResize (int w, int h) override
    {
        if (hostGui == nullptr) return false;
        const float sc = guiScale();
        return hostGui->request_resize (host, (uint32_t) std::lround (w * sc), (uint32_t) std::lround (h * sc));
    }

    void queue (const ParamEvent& e)
    {
        {
            std::lock_guard<std::mutex> g (lock);
            pendingOut.push_back (e);
        }
        if (hostParams != nullptr)
            hostParams->request_flush (host);
    }

    float guiScale() const
    {
#if defined(__APPLE__)
        return 1.0f;
#else
        return scale > 0.0f ? scale : (view ? view->getScale() : 1.0f);
#endif
    }

    const clap_host* host;
    const clap_host_params* hostParams = nullptr;
    const clap_host_gui* hostGui = nullptr;
    const clap_host_timer_support* hostTimer = nullptr;
    clap_id timerId = CLAP_INVALID_ID;
    ms::SpiralCore core;
    std::mutex lock;
    std::deque<ParamEvent> pendingOut;

    std::unique_ptr<ms::PlatformView> view;
    void* parentWindow = nullptr;
    float scale = 0.0f;
};

// --- audio ports: one stereo in, one stereo out, in-place capable --------------------------
const clap_plugin_audio_ports ClapSpiral::audioPorts = {
    [] (const clap_plugin*, bool) -> uint32_t { return 1; },
    [] (const clap_plugin*, uint32_t index, bool isInput, clap_audio_port_info* info) -> bool
    {
        if (index != 0) return false;
        info->id = isInput ? 0 : 1;
        std::snprintf (info->name, sizeof info->name, "%s", isInput ? "Input" : "Output");
        info->flags = CLAP_AUDIO_PORT_IS_MAIN | CLAP_AUDIO_PORT_SUPPORTS_64BITS | CLAP_AUDIO_PORT_PREFERS_64BITS;
        info->channel_count = 2;
        info->port_type = CLAP_PORT_STEREO;
        info->in_place_pair = isInput ? 1 : 0;
        return true;
    }
};

// --- params ------------------------------------------------------------------------------
const clap_plugin_params ClapSpiral::params = {
    [] (const clap_plugin*) -> uint32_t { return ms::kNumParams; },
    [] (const clap_plugin*, uint32_t index, clap_param_info* info) -> bool
    {
        if (index >= ms::kNumParams) return false;
        const auto& p = ms::kParams[index];
        std::memset (info, 0, sizeof *info);
        info->id = index;
        info->flags = (p.automatable ? CLAP_PARAM_IS_AUTOMATABLE : 0) | (p.steps > 0 ? CLAP_PARAM_IS_STEPPED : 0);
        std::snprintf (info->name, sizeof info->name, "%s", p.name);
        info->module[0] = 0;
        info->min_value = p.min;
        info->max_value = p.max;
        info->default_value = p.def;
        return true;
    },
    [] (const clap_plugin* pl, clap_id id, double* value) -> bool
    {
        if (id >= ms::kNumParams) return false;
        *value = static_cast<ClapSpiral*> (pl->plugin_data)->core.params.get (id);
        return true;
    },
    [] (const clap_plugin*, clap_id id, double value, char* out, uint32_t size) -> bool
    {
        if (id >= ms::kNumParams) return false;
        std::snprintf (out, size, "%s", ms::toText (id, value).c_str());
        return true;
    },
    [] (const clap_plugin*, clap_id id, const char* text, double* value) -> bool
    {
        return id < ms::kNumParams && ms::fromText (id, text, *value);
    },
    [] (const clap_plugin* pl, const clap_input_events* in, const clap_output_events* out)
    {
        auto* s = static_cast<ClapSpiral*> (pl->plugin_data);
        s->applyInEvents (in);
        s->flushOutEvents (out);
    }
};

// --- state -------------------------------------------------------------------------------
const clap_plugin_state ClapSpiral::state = {
    [] (const clap_plugin* pl, const clap_ostream* stream) -> bool
    {
        const std::string s = static_cast<ClapSpiral*> (pl->plugin_data)->core.saveState();
        size_t done = 0;
        while (done < s.size())
        {
            const int64_t w = stream->write (stream, s.data() + done, s.size() - done);
            if (w <= 0) return false;
            done += (size_t) w;
        }
        return true;
    },
    [] (const clap_plugin* pl, const clap_istream* stream) -> bool
    {
        std::string data;
        char buf[512];
        for (;;)
        {
            const int64_t r = stream->read (stream, buf, sizeof buf);
            if (r <= 0) break;
            data.append (buf, (size_t) r);
            if (data.size() > 65536) break;
        }
        return static_cast<ClapSpiral*> (pl->plugin_data)->core.loadState (data.data(), data.size());
    }
};

const clap_plugin_latency ClapSpiral::latency = { [] (const clap_plugin*) -> uint32_t { return 0; } };

// --- gui ---------------------------------------------------------------------------------
const clap_plugin_gui ClapSpiral::gui = {
    [] (const clap_plugin*, const char* api, bool floating) -> bool { return ! floating && api && ! std::strcmp (api, kGuiApi); },
    [] (const clap_plugin*, const char** api, bool* floating) -> bool { *api = kGuiApi; *floating = false; return true; },
    [] (const clap_plugin*, const char* api, bool floating) -> bool { return ! floating && api && ! std::strcmp (api, kGuiApi); },
    [] (const clap_plugin* pl)
    {
        auto* s = static_cast<ClapSpiral*> (pl->plugin_data);
        if (s->hostTimer != nullptr && s->timerId != CLAP_INVALID_ID)
            s->hostTimer->unregister_timer (s->host, s->timerId);
        s->timerId = CLAP_INVALID_ID;
        s->view.reset();
    },
    [] (const clap_plugin* pl, double sc) -> bool
    {
        auto* s = static_cast<ClapSpiral*> (pl->plugin_data);
        s->scale = (float) sc;
        if (s->view) s->view->setScaleHint ((float) sc);
        return true;
    },
    [] (const clap_plugin* pl, uint32_t* w, uint32_t* h) -> bool
    {
        auto* s = static_cast<ClapSpiral*> (pl->plugin_data);
        const float sc = s->guiScale();
        *w = (uint32_t) std::lround (s->core.uiWidth.load() * sc);
        *h = (uint32_t) std::lround (s->core.uiHeight.load() * sc);
        return true;
    },
    [] (const clap_plugin*) -> bool { return true; },
    [] (const clap_plugin*, clap_gui_resize_hints* hints) -> bool
    {
        hints->can_resize_horizontally = true;
        hints->can_resize_vertically = true;
        hints->preserve_aspect_ratio = true;
        hints->aspect_ratio_width = ms::SpiralCore::defaultWidth;
        hints->aspect_ratio_height = ms::SpiralCore::defaultHeight;
        return true;
    },
    [] (const clap_plugin* pl, uint32_t* w, uint32_t* h) -> bool
    {
        auto* s = static_cast<ClapSpiral*> (pl->plugin_data);
        const float sc = s->guiScale();
        int lw = (int) std::lround (*w / sc), lh = (int) std::lround (*h / sc);
        ms::ui::Editor::constrain (lw, lh);
        *w = (uint32_t) std::lround (lw * sc);
        *h = (uint32_t) std::lround (lh * sc);
        return true;
    },
    [] (const clap_plugin* pl, uint32_t w, uint32_t h) -> bool
    {
        auto* s = static_cast<ClapSpiral*> (pl->plugin_data);
        const float sc = s->guiScale();
        int lw = (int) std::lround (w / sc), lh = (int) std::lround (h / sc);
        ms::ui::Editor::constrain (lw, lh);
        s->core.uiWidth.store (lw);
        s->core.uiHeight.store (lh);
        if (s->view) s->view->setLogicalSize (lw, lh);
        return true;
    },
    [] (const clap_plugin* pl, const clap_window* window) -> bool
    {
        auto* s = static_cast<ClapSpiral*> (pl->plugin_data);
#if defined(_WIN32)
        void* parent = window->win32;
#elif defined(__APPLE__)
        void* parent = window->cocoa;
#else
        void* parent = reinterpret_cast<void*> (window->x11);
#endif
        s->view = ms::PlatformView::create (parent, s->core, *s, s->core.uiWidth.load(), s->core.uiHeight.load(), s->scale);
#if defined(__linux__)
        if (s->view && s->hostTimer != nullptr && s->timerId == CLAP_INVALID_ID)
            s->hostTimer->register_timer (s->host, 16, &s->timerId);
#endif
        return s->view != nullptr;
    },
    [] (const clap_plugin*, const clap_window*) -> bool { return false; },
    [] (const clap_plugin*, const char*) {},
    [] (const clap_plugin*) -> bool { return true; },
    [] (const clap_plugin*) -> bool { return true; }
};

const clap_plugin_timer_support ClapSpiral::timerSupport = {
    [] (const clap_plugin* pl, clap_id)
    {
        auto* s = static_cast<ClapSpiral*> (pl->plugin_data);
        if (s->view) s->view->idle();
    }
};

// --- factory / entry ---------------------------------------------------------------------
const clap_plugin_factory kFactory = {
    [] (const clap_plugin_factory*) -> uint32_t { return 1; },
    [] (const clap_plugin_factory*, uint32_t i) -> const clap_plugin_descriptor* { return i == 0 ? &kDescriptor : nullptr; },
    [] (const clap_plugin_factory*, const clap_host* host, const char* id) -> const clap_plugin*
    {
        if (! clap_version_is_compatible (host->clap_version) || std::strcmp (id, kDescriptor.id) != 0)
            return nullptr;
        return &(new ClapSpiral (host))->plugin;
    }
};
} // namespace

extern "C" CLAP_EXPORT const clap_plugin_entry clap_entry = {
    CLAP_VERSION_INIT,
    [] (const char*) -> bool { return true; },
    [] () {},
    [] (const char* id) -> const void* { return ! std::strcmp (id, CLAP_PLUGIN_FACTORY_ID) ? &kFactory : nullptr; }
};
