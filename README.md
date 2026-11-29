# Modern Spiral

A ground-up, framework-free rebuild of the *Photosounder Spiral (Computer Music edition)*
pitch-spiral analyser. The original `SpiralCM.dll` was reverse engineered with Ghidra/REA;
the recovered algorithm is documented in [docs/REVERSE_ENGINEERING.md](docs/REVERSE_ENGINEERING.md).

One octave per turn, C at 12 o'clock: a pitch always lands at the same angle, so chords,
harmonics and tuning are visible at a glance. Colours follow the original exactly
(hue = 2.5·t² over 20 Hz–22 kHz, equal-luminance wheel, sRGB display transfer): red bass,
green mids, blue highs.

## Audio is never touched

* `process()` copies input to output only when the host uses separate buffers (`memcpy`,
  NaN payloads preserved); in place it does nothing. 32- and 64-bit processing, zero latency,
  zero tail, no parameter affects audio.
* The audio thread's only extra work is writing samples into a wait-free ring buffer, and only
  while an editor is open.
* `PassthroughTest` (ctest) checks bit-exactness with random values, denormals, ±0, ±inf,
  NaN payloads and extremes; float and double; 1, 2 and 6 channels; in place and out of place;
  four sample rates. The Steinberg VST3 validator also runs in CI.

## Light on the host

* No framework. Plain C++20 core, own FFT, own OpenGL 3.3 renderer.
* Everything visual runs on a dedicated render thread: the FFT (one complex FFT for both
  channels), the colour table, and the GPU drawing (spiral fragment shader plus a signed-distance
  vector UI shader). The host's UI thread only forwards mouse input.
* Silence, idle and freeze cost almost nothing (no FFT, no redraw).

## UI

The layout follows the original: light panel, round bezel, note names around the disc, Colour
Gain knob card in the corner. Modern touches:

* Crisp vector rendering at any size (65 %–300 %) and DPI, with Inter typography.
* Note names glow with the energy of their pitch class.
* Live pitch readout (note, Hz, cents) for the strongest pitch, or under the cursor.
* Display popover: frequency or stereo colours (the original's hidden stereo mode),
  smooth or sharp bands, persistence, and A4 tuning. Freeze button.

## Formats and platforms

| | Windows | macOS | Linux |
|---|---|---|---|
| VST3 | ✓ with UI | builds, UI pending (Cocoa view) | builds, UI pending (X11 view) |
| CLAP | ✓ with UI | builds, UI pending | builds, UI pending |
| AU | – | planned via the VST3 SDK AU wrapper | – |

## Build

CMake ≥ 3.25 and a C++20 compiler. Dependencies (VST3 SDK 3.8, CLAP 1.2.6, stb_truetype,
Inter font) are fetched at configure time.

```powershell
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Outputs: `build/VST3/Release/ModernSpiral.vst3` and `build/CLAP/.../Modern Spiral.clap`.
CI builds and tests all three platforms on every push.

## Layout

```
src/core/      SpiralCore (process + state), Params, AnalysisTap, FFT, Analyzer, ColourScience, SpiralGeometry
src/ui/        GL loader, SDF Renderer + font atlas, SpiralPass (shader), Editor (layout/widgets/interaction)
src/platform/  PlatformView: Win32 + WGL render thread (macOS/Linux next)
src/vst3/      VST3 SingleComponentEffect + IPlugView
src/clap/      CLAP plugin + gui extension
tests/         bit-exact and analysis tests
```

Legal: independent reimplementation for interoperability and study; no code or artwork from
the original. Inter is licensed under the SIL Open Font License 1.1.
