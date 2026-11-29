# SpiralCM.dll — reverse-engineering notes

Target: `SpiralCM.dll` (Photosounder Spiral, Computer Music edition), PE32 x86 VST2,
SHA-256 `cf6ee2ad8715468e5366b17de002350b675f7f6e64c9b4444cdfde836ddd5311`, built 2018.
Tooling: REA + Ghidra 12.1.3 (headless), static analysis only. Nothing was executed.

Every address below is a Ghidra virtual address in the original image (base `0x10000000`).
"Observed" = read directly from code or data. "Inferred" = reasoned from observed code.

## 1. What the plugin is

* VST2 effect, 2 in / 2 out. It is a pure analyser and never changes the audio.
* Exactly one host parameter: **Colour Gain**, unit `x`, range 0..40, default 1, step 0.01
  (observed: `FUN_100158e0` called from `FUN_1000f040` @ `0x1000f13a..0x1000f16f`).
* Fixed window 576 x 592 px, software framebuffer of 64-bit pixels holding three 12-bit
  **linear** channels (R in high dword bits 0-11, G in low dword bits 12-23, B in bits 0-11).
  `FUN_1000e510` converts it to a 24-bit BGR DIB through a 4096-entry LUT built by
  `FUN_1000e440`: the exact sRGB transfer (`x * 12.92` below 0.0031308, else `1.055 x^(1/2.4) - 0.055`).
* Spiral drawing area is 512 x 512 px at offset (+0x28, +0x2c) in that framebuffer.
* Embedded PNG resources: 3 font atlases (12/15/48 px), knob filmstrip (60x60, 192 frames),
  shadow, Computer Music logo, Photosounder Spiral logo. The rest of the UI is procedural
  (`FUN_1000d110`: note letters at `pi*k/12 - pi/2`, knob frame, gamma 2.2 compositing).
* Strings show host sniffing (cubase, reaper, logic, ...), a `Spiral Preferences.dat` file
  with `Colour gain %g`, and a frame-rate warning: the original only redraws when the host
  calls `process()`, so large host buffers give a low frame rate.

## 2. Audio path (observed)

The audio callback only copies input samples into a 2-channel ring buffer guarded by a
Win32 semaphore (`FUN_1000a9c0` takes it from the UI side). Output equals input.

## 3. Analysis (`FUN_1000a9c0`, `FUN_10007690`)

* FFT size `N = nice_size(sr * 7500 / 44100)` (`FUN_1000f040` @ `0x1000fc44`), where
  `nice_size` (`FUN_10003030`) picks the next value from a table of FFT-friendly sizes
  (…, 8000, 10000, 11520, …). N = 8000 at 44.1 kHz (~0.18 s window).
* Window: Blackman `0.42 - 0.5 cos + 0.08 cos2` (`FUN_10002fa0`).
* Per UI frame: copy the latest N samples of L and R, window, real FFT (FFTPACK-style
  halfcomplex, normalised by `1/sqrt(N)`), magnitude `|X_k|` for `k < N/2`.
* No temporal smoothing. After 16 frames without new audio the spectrum is cleared
  (`FUN_10011000`, counter at +0x17c).

## 4. Per-bin colour (`FUN_1000b9f0` part 1, `FUN_1000b000`, `FUN_1000af10`)

For each bin k (with half-bin entries interleaved, so the colour array has N entries):

```
f_k   = max(1, k * sr / N)
a_k   = (|L_k| + |R_k|) * 0.05 * 0.5 * f_k ^ log10(4)     // +3.6 dB/oct tilt
I     = min(12285, int(2047.5 * (gain * a_k) ^ 1.5))       // exponent 1.5 at +0xe0
rgb   = I * hue[2k]                                        // 12-bit linear
rgb   = spill(rgb)                                          // FUN_1000af10
col[2k]   = rgb
col[2k-1] = same with (a_{k-1} + a_k) / 2 and hue[2k-1]
col[N-1]  = background
```

`spill` (FUN_1000af10): if any channel > 4095, keep luminance
`Y = 0.125 R + 0.68 G + 0.195 B` and desaturate towards white; if `Y` itself saturates,
output white.

### Hue table (`FUN_1000abb0`, built once when +0x70 is set)

```
f      = max(1, i * 0.5 * sr / N)                // i = half-bin index
t      = (ln f - ln 20) / (ln 22000 - ln 20)     // 0..1 over 20 Hz..22 kHz
hue    = 2.5 * t^2                               // 0 .. 2.5, period 3  (x87 pow(ST1=t, ST0=2))
for c in 0..2:                                   // R, G, B
    x = wrap(hue - c) into [-1, 2], clamp to [-1, 1]
    v = |x| <= 0.5 ? 1 : Lstar_inv((1 - |x|) * 2)   // CIE L* -> Y
k      = 1.5 + 0.5 cos(2 pi |frac(hue) - 0.5|)
scale  = k * L / (0.125 v_R + 0.68 v_G + 0.195 v_B)  // L = 1/3, saturation = 1
rgb    = scale * v
```

Result: bass is red (hue 0 at 20 Hz), about 460 Hz is yellow, about 1.7 kHz is pure green,
about 10 kHz is pure blue and 22 kHz turns magenta. All hues have the same perceived luminance.

Correction (second pass): the first reading took the x87 helper at 0x10042b90 as `ST0^ST1`.
Three independent call sites (the f^log10(4) tilt, the 10^x pitch mapping and the sRGB LUT's
x^(1/2.4)) prove it computes `ST1^ST0`, so the hue is `2.5 * t^2`, not `2.5 * 2^t`.

### Stereo colour mode (present but forced off in the CM build)

`+0xe8` is set to 0 at the top of `FUN_1000b9f0`, so the CM build always uses the hue table.
The alternative mode indexes a 65537-entry LUT with `2R/(L+R) * 32768`, built from cubic
Bézier curves through (left, centre, right) = R (0.8, 0, 0), G (0, 0.147, 0), B (0, 0, 0.512).
All three have the same luminance (0.1) under the weights above.

## 5. Spiral geometry (`FUN_1000b9f0` part 2, built when +0x70 is set)

The code precomputes a LUT for the 512 x 512 area with 32 bytes per pixel:

```
d      = 512 * 0.046875 = 24 px per turn (one octave per turn)
dx,dy  = x - 256.5, y - 256.5
theta  = atan2(dy, dx) + pi/2, wrapped to [0, 2pi)   // 0 at 12 o'clock, clockwise
r      = sqrt(dx^2 + dy^2)
t      = (r + d - d * theta / 2pi) / d
n      = trunc(t), u = frac(t)                        // turn index, position across band
octave = n + theta / 2pi                              // stored at +0, log2(f / C0)
f      = C0 * 2^octave,  C0 = 16.351597831287414 Hz   // stored at +8; C is at the top
a      = |u - 0.5|
mode 0 (smooth): a = (1 - cos(pi a)) / 2
mode 1 (sharp) : a = max(0, ((a d - (d/2 - 1)) / 2) / (d/2 - (d/2 - 1)))   // 1-px AA edge
bin    = 2 * N * f / sr                                // half-bin index
pixel  = (1 - a) * lerp(col, bin) + a * lerp(col, bin * (u >= 0.5 ? 2 : 0.5))
```

Bins at or above 22 kHz (`N * 44000 / sr` half-bins) get weight 0. So each pixel blends its
own pitch with the same pitch class one octave away, which makes the turns join without seams.
Weights are Q15 and the final blend is `(sum col * w) >> 15`.

## 6. Mouse readout (`FUN_10011570`)

The readout shows `freq: %4.1f Hz %s%d %+03d` (note name, octave, cents) taken from the per-pixel
LUT. Note names: `C C# D D# E F F# G G# A A# B` (`0x1004a720`). Hot zones open
photosounder.com and computermusic.co.uk.

## 7. Choices in the modern rebuild (not in the original)

* Framework-free: plain C++ core, own FFT, own OpenGL renderer; VST3 SDK and CLAP wrappers.

* Power-of-two FFT (8192 at 44.1/48 kHz, about the same 0.17-0.18 s window), so it can use
  `juce::dsp::FFT` (vDSP / IPP / fallback).
* The redraw rate does not depend on the host buffer. The UI timer pulls from a lock-free
  ring at 60 Hz, so the original "low frame rate" problem is gone.
* No per-pixel LUT: the spiral mapping runs in a fragment shader at native resolution
  (OpenGL 3.2), and the FFT runs on the GL thread. The window can be resized and is DPI aware.
* New visual options, all off by default so the original look is unchanged: stereo
  colour mode, persistence (decay), freeze, A4 reference tuning, sharp or smooth bands.
* `processBlock` never writes to the buffer, and double precision is supported natively.
  So 64-bit hosts get a bit-exact pass-through with no float round trip.
