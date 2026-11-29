# Modern Spiral

A modern, cross-platform rebuild of the *Photosounder Spiral (Computer Music edition)*
visual analyser. It was reconstructed from `SpiralCM.dll` with Ghidra/REA; the recovered
algorithm is in [docs/REVERSE_ENGINEERING.md](docs/REVERSE_ENGINEERING.md).

The spiral shows one octave per turn with C at 12 o'clock. A pitch therefore always lands at
the same angle, so chords, harmonics and tuning are visible at a glance. Colour encodes
frequency (bass red, mids green, highs blue), or optionally the stereo position.

## The audio is never touched

* `processBlock` only *reads* the buffer: output == input, bit for bit.
* Native double-precision processing, so 64-bit hosts get no float round trip.
* Zero latency, zero tail, no parameters that affect audio. Host bypass is exact too.
* The audio thread does one cheap thing: it copies samples into a wait-free ring buffer,
  and only while the editor is open. No locks, no allocation, no FFT on the audio thread.
* `PassthroughTest` (run by `ctest`) checks bit-exactness with random values, denormals,
  ±0, ±inf, NaN and max values, for float and double, mono and stereo, many block sizes
  and sample rates.

## Light on the host's UI thread

* The spiral is drawn by a fragment shader on the GPU; the FFT and colour table run on
  JUCE's OpenGL render thread. The host UI thread (e.g. FL Studio's) only triggers frames
  and repaints the static panel when it changes.
* One complex FFT analyses both channels. Silence, idle and freeze skip the work, and
  idle probing drops to 15 Hz.

## Improvements over the original

| Original (2013/2018) | Modern Spiral |
|---|---|
| Fixed 576×592 window, Windows-only 32-bit VST2 | Freely resizable (60 %–400 %), HiDPI aware, VST3 / AU / LV2 / Standalone, Win / macOS (universal) / Linux |
| Redraws only when the host calls `process()` ("set your buffer < 40 ms" warning) | Up to 60 fps regardless of buffer size; GPU rendering, analysis off the UI thread |
| Semaphore between audio and UI threads | Wait-free ring buffer |
| One knob (Colour Gain) | Colour Gain plus persistence, freeze, smooth/sharp bands, stereo colours, A4 tuning (all visual only) |
| Bitmap knobs and fonts | Same layout (panel, bezel, note ring, corner knob), redrawn as crisp vector UI; extras behind a cog |

## Build

Requirements: CMake ≥ 3.22 and a C++20 compiler (Visual Studio 2022 Build Tools with the
*Desktop development with C++* workload, Xcode 14+, or GCC 11+/Clang 14+).

```powershell
cmake -B build -DMODERNSPIRAL_JUCE_DIR=C:/path/to/JUCE   # omit to fetch JUCE 8.0.12
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Outputs are in `build/ModernSpiral_artefacts/Release/` (`VST3/Modern Spiral.vst3`, `AU/` on
macOS, `LV2/` on Linux, `Standalone/`). The GitHub Actions workflow builds and tests all
three platforms.

Copy the `.vst3` bundle to `C:\Program Files\Common Files\VST3` (Windows),
`~/Library/Audio/Plug-Ins/VST3` (macOS; AU goes to `~/Library/Audio/Plug-Ins/Components`),
or `~/.vst3` (Linux).

## Layout

```
Source/AnalysisTap.h        wait-free audio -> UI sample tap
Source/PluginProcessor.*    read-only processor, parameters, state
Source/SpiralAnalyzer.*     Blackman window + FFT + per-bin colour (GL thread)
Source/ColourScience.*      equal-luminance hue wheel, highlight spill, gamma
Source/SpiralGL.*           OpenGL 3.2 renderer: colour texture + spiral fragment shader
Source/SpiralGeometry.h     spiral mapping (CPU copy for the pitch readout)
Source/PluginEditor.*       scalable UI
Tests/PassthroughTest.cpp   bit-exact verification
```

Legal note: this is an independent reimplementation for interoperability and study. It
contains no code or artwork from the original; only the visual algorithm was re-derived.
