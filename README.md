# Modern Spiral

**A free, open-source pitch-spiral spectrum analyser for VST3, CLAP and AU on Windows, macOS
and Linux.** It is a clean-room rebuild of the *Computer Music* edition of Photosounder Spiral,
reconstructed by reverse engineering and written from scratch in plain C++ with a GPU-rendered UI.

> **About the original.** [Photosounder Spiral](https://photosounder.com/spiral/) is a music
> analysis plug-in by Michel Rouzic (Photosounder). It coils the spectrum into a spiral inside
> a chromatic circle, so every note has a fixed angle. A free cut-down build, `SpiralCM.dll`
> (2018, 32-bit Windows VST2), was given away with *Computer Music* magazine. That build is what
> this project reverse engineered. The commercial Spiral (US$99) does much more: stereo-position
> colours, slowed-down playback of recorded audio, adjustable analysis resolution, a rotatable
> view so the scale root sits on top, and harmonic overlays. **If you like the idea, support the
> author and buy the real thing.** Modern Spiral is not affiliated with Photosounder; it contains
> no code or artwork from the original.

## Reading the spiral

* **One turn = one octave.** C is at 12 o'clock and pitch rises clockwise and outwards. The
  same note in every octave lines up on the same spoke.
* **Colour = frequency** with equal perceived brightness: red bass, yellow-green mids,
  blue highs (or *Stereo* mode: red left, green centre, blue right).
* **Brightness = level**, tilted by about +3.6 dB/oct so that a typical mix reads evenly.
* Note names glow with the energy of their pitch class. The strongest pitch is shown top
  right; hover the disc and the pitch under the cursor (note, Hz, cents) appears bottom left.

## Features

* **Bit-exact pass-through.** Audio is never modified (32- and 64-bit, any matching channel
  layout, zero latency). Verified by a test suite and the Steinberg validator in CI.
* **Faithful.** Same spiral mapping, FFT window, spectral tilt, colour wheel, highlight
  roll-off and sRGB transfer as the original. See [docs/REVERSE_ENGINEERING.md](docs/REVERSE_ENGINEERING.md).
* **Light.** Analysis and drawing run on their own render thread on the GPU. The static UI is
  cached, silence and hidden windows cost almost nothing, and the host UI thread is never blocked.
* **Modern UI.** Resizable 70 to 300 %, HiDPI-sharp, light and dark themes. It keeps the
  original's layout (centred disc, note ring, Colour Gain card in the corner).
* **Remembers you.** Your last settings and window size become the defaults for new instances.
  Projects still recall their own state.

## Controls

| Control | Action |
|---|---|
| Colour Gain knob | drag (Shift = fine), mouse wheel, **double-click = type a value**, Ctrl/Cmd-click = reset |
| ❄ button | freeze the picture |
| ☰ button | Display panel: Frequency/Stereo colours, Smooth/Sharp bands, Light/Dark theme, Persistence, A4 tuning |
| Persistence / A4 | drag or wheel, double-click to type a value, Ctrl/Cmd-click = reset |
| Corner grip | resize (aspect ratio kept) |

Defaults: Colour Gain 2.9, Persistence 50 %, Frequency colours, Smooth bands, A4 = 440 Hz, Light theme.

## Install

Download the zip for your OS from [Releases](../../releases), then copy:

| Format | Windows | macOS | Linux |
|---|---|---|---|
| VST3 | `C:\Program Files\Common Files\VST3\` | `~/Library/Audio/Plug-Ins/VST3/` | `~/.vst3/` |
| CLAP | `C:\Program Files\Common Files\CLAP\` | `~/Library/Audio/Plug-Ins/CLAP/` | `~/.clap/` |
| AU | n/a | `~/Library/Audio/Plug-Ins/Components/` | n/a |

The plug-ins are unsigned. On macOS, run `xattr -dr com.apple.quarantine <plugin>` if the host
refuses to load them.

## Build

Requires CMake ≥ 3.25 and a C++20 compiler (MSVC 2022, Xcode 14+, GCC 11+/Clang 14+); Linux also
needs `libx11-dev` and `libgl1-mesa-dev`. All dependencies are fetched automatically.

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
# macOS AU: cmake -B build-au -G Xcode -DMODERNSPIRAL_AU=ON && cmake --build build-au --config Release --target ModernSpiral_AU
```

## Architecture

```
src/core/      format-independent: bit-exact process(), params + presets, wait-free audio tap,
               radix-2 FFT, analyser, colour science, spiral geometry, user preferences
src/ui/        OpenGL 3.3 loader, signed-distance vector renderer + Inter font atlas,
               spiral fragment shader, editor (layout, widgets, text entry, themes)
src/platform/  native child view + render thread: Win32/WGL, Cocoa/NSOpenGL, X11/GLX
src/vst3/      VST3 SingleComponentEffect + IPlugView        (Steinberg VST3 SDK, MIT)
src/clap/      CLAP plug-in + gui / timer extensions        (CLAP, MIT)
tests/         bit-exact, colour, geometry and state tests
```

The audio thread does nothing but an optional `memcpy` and, while an editor is open, a copy into
a wait-free ring buffer. Everything else (the FFT, colours, GPU drawing) runs on the editor's
render thread.

## License

MIT, see [LICENSE](LICENSE). Third-party components are listed in
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). Photosounder and Spiral are trademarks of their
owner.
