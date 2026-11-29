#pragma once

#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>

// Parameter model shared by every plugin format. Values are stored as PLAIN values in atomics
// so the audio thread, the render thread and the host UI thread can all read them lock-free.
namespace ms
{
enum ParamId : uint32_t
{
    kGain = 0,     // original "Colour Gain", 0..40 x, default 1
    kBandStyle,    // 0 smooth, 1 sharp (original LUT modes 0/1)
    kColourMode,   // 0 frequency hue (original), 1 stereo position (hidden mode in original)
    kDecay,        // visual persistence 0..0.98
    kTuning,       // A4 reference, 415..466 Hz
    kFreeze,       // hold picture
    kTheme,        // 0 light, 1 dark
    kNumParams
};

struct ParamInfo
{
    const char* key;      // stable id used in saved state
    const char* name;
    const char* unit;
    double min, max, def;
    int steps;            // 0 = continuous, otherwise number of steps (choices - 1)
    bool automatable;
};

inline constexpr std::array<ParamInfo, kNumParams> kParams { {
    { "gain",   "Colour Gain", "x",  0.0,   40.0,  2.9,   0, true  },
    { "bands",  "Band Style",  "",   0.0,   1.0,   0.0,   1, false },
    { "colour", "Colour Mode", "",   0.0,   1.0,   0.0,   1, false },
    { "decay",  "Persistence", "%",  0.0,   0.98,  0.5,   0, false },
    { "tuning", "A4 Tuning",   "Hz", 415.0, 466.0, 440.0, 0, false },
    { "freeze", "Freeze",      "",   0.0,   1.0,   0.0,   1, false },
    { "theme",  "Theme",       "",   0.0,   1.0,   0.0,   1, false },
} };

// Gain uses a skewed curve so 2.0 x sits at the knob centre (0..40 is a huge range).
inline constexpr double kGainSkew = 0.23137821315975915;   // log(0.5) / log(2/40)

inline double toPlain (uint32_t id, double norm) noexcept
{
    const auto& p = kParams[id];
    norm = norm < 0.0 ? 0.0 : (norm > 1.0 ? 1.0 : norm);
    if (id == kGain)
        return p.min + (p.max - p.min) * std::pow (norm, 1.0 / kGainSkew);
    double v = p.min + (p.max - p.min) * norm;
    if (p.steps > 0)
        v = std::round (v);
    return v;
}

inline double toNorm (uint32_t id, double plain) noexcept
{
    const auto& p = kParams[id];
    double n = (plain - p.min) / (p.max - p.min);
    n = n < 0.0 ? 0.0 : (n > 1.0 ? 1.0 : n);
    if (id == kGain)
        return std::pow (n, kGainSkew);
    return n;
}

inline double clampPlain (uint32_t id, double plain) noexcept
{
    const auto& p = kParams[id];
    if (! (plain == plain)) return p.def;
    plain = plain < p.min ? p.min : (plain > p.max ? p.max : plain);
    return p.steps > 0 ? std::round (plain) : plain;
}

inline std::string toText (uint32_t id, double plain)
{
    char buf[64];
    switch (id)
    {
        case kGain:       std::snprintf (buf, sizeof buf, "%.2f x", plain); break;
        case kBandStyle:  return plain > 0.5 ? "Sharp" : "Smooth";
        case kColourMode: return plain > 0.5 ? "Stereo" : "Frequency";
        case kDecay:      std::snprintf (buf, sizeof buf, "%d %%", (int) std::lround (plain * 100.0)); break;
        case kTuning:     std::snprintf (buf, sizeof buf, "%.1f Hz", plain); break;
        case kFreeze:     return plain > 0.5 ? "On" : "Off";
        case kTheme:      return plain > 0.5 ? "Dark" : "Light";
        default:          buf[0] = 0; break;
    }
    return buf;
}

inline bool fromText (uint32_t id, const char* text, double& plainOut) noexcept
{
    if (text == nullptr) return false;
    if (id == kBandStyle)  { plainOut = (text[0] == 'S' && text[1] == 'h') || text[0] == '1' ? 1.0 : 0.0; return true; }
    if (id == kColourMode) { plainOut = (text[0] == 'S' || text[0] == '1') ? 1.0 : 0.0; return true; }
    if (id == kFreeze)     { plainOut = (text[0] == 'O' && text[1] == 'n') || text[0] == '1' ? 1.0 : 0.0; return true; }
    if (id == kTheme)      { plainOut = (text[0] == 'D' || text[0] == 'd' || text[0] == '1') ? 1.0 : 0.0; return true; }
    char* end = nullptr;
    double v = std::strtod (text, &end);
    if (end == text) return false;
    if (id == kDecay) v *= 0.01;
    plainOut = clampPlain (id, v);
    return true;
}

class ParamStore
{
public:
    ParamStore() noexcept
    {
        for (uint32_t i = 0; i < kNumParams; ++i)
            values[i].store ((float) kParams[i].def, std::memory_order_relaxed);
    }

    float get (uint32_t id) const noexcept           { return values[id].load (std::memory_order_relaxed); }
    double getNorm (uint32_t id) const noexcept      { return toNorm (id, get (id)); }
    void set (uint32_t id, double plain) noexcept
    {
        values[id].store ((float) clampPlain (id, plain), std::memory_order_relaxed);
        version.fetch_add (1, std::memory_order_release);
    }
    void setNorm (uint32_t id, double norm) noexcept { set (id, toPlain (id, norm)); }

    // Bumped on every change; the UI uses it to know when to redraw.
    uint32_t getVersion() const noexcept { return version.load (std::memory_order_acquire); }

private:
    std::array<std::atomic<float>, kNumParams> values;
    std::atomic<uint32_t> version { 0 };
};
} // namespace ms
