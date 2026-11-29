#pragma once

#include <atomic>
#include <cstring>
#include <string>
#include "AnalysisTap.h"
#include "Params.h"
#include "Preferences.h"

namespace ms
{
// Format-independent plugin core. One instance per plugin instance.
//
// Audio contract: process() copies input to output only when the host uses separate
// buffers (memcpy, bit-exact, NaN payloads preserved). When the host processes in place it
// touches nothing. There is no latency, no tail and no parameter that affects audio.
class SpiralCore
{
public:
    static constexpr int defaultWidth = 576, defaultHeight = 592;   // logical UI size (original window)

    ParamStore params;
    AnalysisTap tap;

    // New instances start from the user's last used settings (global preferences file).
    explicit SpiralCore (bool usePreferences = true)
    {
        if (usePreferences)
        {
            const std::string p = prefs::read();
            if (! p.empty())
                loadState (p.data(), p.size());
            params.set (kFreeze, 0.0);   // never start frozen
        }
    }

    // Called on the UI thread after the user changes something in the editor.
    void savePreferences() const
    {
        std::string s = saveState();
        prefs::write (s);
    }

    void setSampleRate (double sr) noexcept { sampleRate.store (sr > 0.0 ? sr : 44100.0, std::memory_order_relaxed); }
    double getSampleRate() const noexcept  { return sampleRate.load (std::memory_order_relaxed); }

    void setEditorOpen (bool open) noexcept { editorsOpen.fetch_add (open ? 1 : -1, std::memory_order_acq_rel); }
    bool isEditorOpen() const noexcept      { return editorsOpen.load (std::memory_order_acquire) > 0; }

    template <typename T>
    void process (const T* const* in, T* const* out, int numIn, int numOut, int numSamples) noexcept
    {
        if (numSamples <= 0)
            return;

        for (int ch = 0; ch < numOut; ++ch)
        {
            if (out[ch] == nullptr)
                continue;
            if (ch < numIn && in[ch] != nullptr)
            {
                if (out[ch] != in[ch])
                    std::memcpy (out[ch], in[ch], sizeof (T) * (size_t) numSamples);
            }
            else
            {
                std::memset (out[ch], 0, sizeof (T) * (size_t) numSamples);   // never happens with matched layouts
            }
        }

        if (numIn > 0 && in[0] != nullptr && isEditorOpen())
            tap.push (in[0], (numIn > 1 && in[1] != nullptr) ? in[1] : in[0], numSamples);
    }

    // ---- UI size, persisted with the session ----------------------------------------------
    std::atomic<int> uiWidth { defaultWidth }, uiHeight { defaultHeight };

    // ---- state: small text blob "MSPR1;gain=1;bands=0;...;w=640;h=680" ---------------------
    std::string saveState() const
    {
        std::string s = "MSPR1";
        char buf[96];
        for (uint32_t i = 0; i < kNumParams; ++i)
        {
            std::snprintf (buf, sizeof buf, ";%s=%.9g", kParams[i].key, (double) params.get (i));
            s += buf;
        }
        std::snprintf (buf, sizeof buf, ";w=%d;h=%d", uiWidth.load(), uiHeight.load());
        s += buf;
        return s;
    }

    bool loadState (const char* data, size_t size)
    {
        if (data == nullptr || size < 5 || std::strncmp (data, "MSPR1", 5) != 0)
            return false;
        const std::string s (data, size);
        size_t pos = 5;
        while (pos < s.size())
        {
            const size_t next = s.find (';', pos + 1);
            const std::string item = s.substr (pos + 1, next == std::string::npos ? std::string::npos : next - pos - 1);
            const size_t eq = item.find ('=');
            if (eq != std::string::npos)
            {
                const std::string key = item.substr (0, eq);
                const double v = std::strtod (item.c_str() + eq + 1, nullptr);
                if (key == "w") uiWidth.store ((int) v);
                else if (key == "h") uiHeight.store ((int) v);
                else
                    for (uint32_t i = 0; i < kNumParams; ++i)
                        if (key == kParams[i].key)
                            params.set (i, v);
            }
            if (next == std::string::npos)
                break;
            pos = next;
        }
        return true;
    }

private:
    std::atomic<double> sampleRate { 44100.0 };
    std::atomic<int> editorsOpen { 0 };
};
} // namespace ms
