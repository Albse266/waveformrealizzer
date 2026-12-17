# Waveform Realizzer

An audio reactive **FFGL 2.1 source plugin for Resolume Arena / Avenue (7.x)**. It
takes a mono or stereo audio input and turns it into visuals generated from
mathematical models. Every model can be changed live from the plugin's parameters
in Resolume.

![Preview of all models](docs/preview.png)

*Frames rendered by the offscreen test host (`tests/render_harness.cpp`) using the
built in stereo test signal. The last frame uses Resolume's mono FFT input with
6-fold symmetry.*

## Visual models

| # | Model | Mathematics | Model A / B / C |
|---|-------|-------------|-----------------|
| 0 | **Oscilloscope** | y(t) traces of the waveform, triggered on a rising zero crossing so periodic sounds stand still. Stereo shows two traces (L above, R below). | Time Window / Amplitude / Trace Spread |
| 1 | **Phase Space / Lissajous** | Stereo: x = L, y = R (goniometer; mono content draws a vertical line). Mono: time delay embedding x = s(t), y = s(t + τ), a Takens style attractor. Beam brightness falls with beam speed, like a phosphor CRT. | Delay τ (mono) / Amplitude / Rotation |
| 2 | **Polar Spectrum** | r(θ) = r₀ + k·S(θ)² + ρ·w(θ). Log frequency spectrum mapped around a circle (left channel on the left, right on the right), plus an inverted inner ring. | Base Radius / Spike Length / Wave Ripple |
| 3 | **Harmonograph** | Two damped pendulums per axis: x = e^(−dt)[sin(f₁t+φ₁)+sin(f₃t+φ₃)]/2, likewise y. Bass, mids and treble push the phases; the dominant spectral peak bends the frequency ratio. | Freq Ratio / Damping / Detune |
| 4 | **Superformula** (Gielis) | r(φ) = (\|cos(mφ/4)\|^n₂ + \|sin(mφ/4)\|^n₃)^(−1/n₁) in nested, counter-rotating layers. Bass pinches n₁, mids and treble drive n₂ and n₃, and the waveform ripples the outline. | Symmetry m / Exponent n / Layers |
| 5 | **Chladni Plate** | Standing waves on a square plate: cos(nπx)cos(mπy) − k·cos(mπx)cos(nπy). Nodal lines glow. The two strongest spectral peaks shift n and m. | Mode n / Mode m / Line Sharpness |
| 6 | **Julia Set** | z → z² + c, with c = r·e^(iθ). Bass swings θ, beats and mids push r. Smooth iteration colouring is modulated by the spectrum. | c Angle / c Radius / Iterations |
| 7 | **Wave Interference** | Superposition of circular waves from N point sources on a ring: Σ aᵢ·sin(k·\|p−sᵢ\| − ωt). Each source's amplitude comes from one slice of the spectrum, alternating L and R. | Sources / Wavelength / Source Spread |

Resolume's parameter list labels **Model A / B / C** with the names for the current
model, and the value display shows real units (degrees, samples, iterations and so
on). This uses FFGL 2.2 display-name events. On hosts that don't support them the
labels stay "Model A/B/C" but the controls still work.

All models are drawn into a feedback buffer. The previous frame is zoomed, rotated,
warped by the bass and faded out. A final pass applies optional kaleidoscope
symmetry, tone mapping, saturation and a beat flash.

## Audio input

| Audio Source | Channels | Notes |
|--------------|----------|-------|
| **Resolume FFT (mono)** (default) | mono | Uses the FFT that Resolume provides to FFGL plugins (routed through Resolume's normal audio analysis for the layer/composition). FFGL only exposes a magnitude spectrum, so the waveform-based models use a waveform synthesised from the spectrum. In Stereo the right channel is its quadrature, so phase space figures stay open. |
| **Audio Input (stereo)** | stereo | Captures the system's **default recording device** directly through [miniaudio](https://miniaud.io) (WASAPI / CoreAudio), giving true stereo waveforms. |
| **System Audio (Win loopback)** | stereo | Windows only: captures what the computer is playing (WASAPI loopback). On macOS use a loopback driver such as BlackHole and pick *Audio Input*. |
| **Test Signal (stereo)** | stereo | Built in 120 BPM groove (kick, bass, panned chord, hats). Useful for setting up a look without audio. |

**Channels** selects Stereo, Mono Mix, Left or Right for every model.

The analysis runs a 2048-point Hann-windowed FFT per channel and maps it onto 512
log-spaced bins (30 Hz–16 kHz, +3 dB/oct tilt). From that it derives RMS levels,
bass/mid/treble bands, the spectral centroid, the four strongest spectral peaks and
a beat envelope from spectral-flux onset detection against an adaptive threshold.
Set **Beat Source** to *Host BPM* to lock beats to Resolume's clock instead.

On macOS, Resolume needs microphone permission (System Settings → Privacy &
Security → Microphone) for the direct capture sources.

## Parameters

| Group | Parameter | Range | What it does |
|-------|-----------|-------|--------------|
| Audio | FFT | buffer | Resolume's audio FFT input |
| | Audio Source | option | see above |
| | Channels | Stereo / Mono Mix / Left / Right | which channels feed the models |
| | Gain | 0–8 | input gain (shown in dB) |
| | Smoothing | 0–1 | attack/release smoothing of all audio features |
| | Beat Source | Audio Onsets / Host BPM | what drives the beat envelope |
| | Beat Sensitivity | 0–1 | onset detection threshold |
| Model | Model | 8 options | visual model |
| | Model A, B, C | 0–1 | model specific (see table above) |
| | Reactivity | 0–2 | how strongly audio modulates the model (0 = static maths) |
| | Speed | 0–4 | animation speed. Loud passages also speed it up |
| | Scale | 0.1–2 | zoom |
| | Spin | −1–1 | continuous rotation |
| Lines | Line Width | 0.5–16 px | width of curve models. Pulses on beats |
| | Glow | 0–1 | soft halo around lines |
| Feedback | Trails | 0–1 | persistence (0 = no trails) |
| | Trail Zoom | −1–1 | trails zoom outward (+) or inward (−) |
| | Trail Rotate | −1–1 | trails rotate |
| | Trail Warp | 0–1 | bass-driven sinusoidal warp of the trails |
| Color | Palette | Spectrum, Neon, Fire, Ice, Acid, Phosphor, Mono | cosine palettes a + b·cos(2π(c·t + d)) |
| | Hue Shift | 0–1 | offset into the palette |
| | Color Cycle | 0–1 | palette animation speed |
| | Color Spread | 0–3 | how much of the palette spans a figure |
| | Saturation | 0–1.5 | |
| | Brightness | 0–3 | exposure before tone mapping |
| | Beat Flash | 0–1 | brightness kick on beats |
| | Symmetry | 1–12 | kaleidoscope folds (1 = off) |
| | Transparent BG | on/off | alpha follows brightness, so you can composite over other layers |

## Install

Download the build for your platform from the GitHub Actions artifacts or the
Releases page:

* **Windows**: copy `WaveformRealizzer.dll` to `Documents\Resolume Arena\Extra Effects\`
  (or Avenue), or to any folder listed in *Preferences → Video → FFGL plugin folders*.
* **macOS**: unzip and copy `WaveformRealizzer.bundle` to
  `~/Documents/Resolume Arena/Extra Effects/`. The bundle is ad-hoc signed, so if
  macOS quarantines it, run
  `xattr -dr com.apple.quarantine ~/Documents/Resolume\ Arena/Extra\ Effects/WaveformRealizzer.bundle`.

Restart Resolume. The plugin appears under **Sources** as *Wave Realizzer*. FFGL
limits plugin names to 16 characters.

## Building

Requirements: CMake ≥ 3.16 and a C++17 compiler. The FFGL SDK and miniaudio are git
submodules:

```sh
git clone --recursive https://github.com/albse266/waveformrealizzer.git
# or, in an existing clone:
git submodule update --init --recursive
```

**Windows** (Visual Studio 2019/2022, x64 only, because the SDK ships a 64-bit GLEW):

```sh
cmake -S . -B build -A x64
cmake --build build --config Release
# -> build/Release/WaveformRealizzer.dll
```

**macOS** (Xcode command line tools, builds a universal arm64 + x86_64 bundle):

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
codesign --force --deep --sign - build/WaveformRealizzer.bundle
# -> build/WaveformRealizzer.bundle
```

**Linux** (for development and tests only, because Resolume doesn't run on Linux):

```sh
sudo apt install libglew-dev libegl-dev libgl-dev libgl1-mesa-dri
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build && ctest --test-dir build --output-on-failure
```

The Linux tests include:

* `test_core`: unit tests for the FFT, the audio analysis (sine peak position,
  stereo separation, beat detection on the test groove, host FFT path, silence) and
  the curve generators.
* `render_harness`: a minimal offscreen FFGL host (EGL + Mesa) that loads the
  built plugin through `plugMain` the way Resolume does. It lists the parameters,
  renders every model, feeds a synthetic Resolume-style FFT buffer, checks
  transparency, display-name events and GL state restoration (Debug builds enable
  the SDK's context-state assertions), and writes frames to `build/renders/`.

CI (`.github/workflows/build.yml`) runs the tests on Linux, builds the Windows DLL
and the macOS bundle, and attaches both to a GitHub release when a `v*` tag is
pushed.

## Project layout

```
src/
  WaveformRealizzer.*   FFGL plugin: parameters, audio routing, render passes
  AudioAnalyzer.*       FFT -> log spectrum, levels, bands, centroid, peaks, onsets
  AudioCapture.*        stereo device / loopback capture (miniaudio)
  Curves.*              line models + polyline -> glowing capsule mesh
  Shaders.h             GLSL 4.1: feedback, lines, field models, output
  TestSignal.h          built in stereo test groove
  FFT.h                 radix-2 FFT
tests/                  unit tests and the offscreen FFGL host
external/ffgl           Resolume FFGL SDK (submodule)
external/miniaudio      miniaudio (submodule)
```

## Adding a model

1. Add an entry to `Mode` in `src/Curves.h` and a name to `kModeNames` and
   `kModelNames` in `src/WaveformRealizzer.cpp`.
2. Map the 0–1 Model A/B/C sliders to useful ranges in `ModelValue()`.
3. Implement it either as a curve generator in `Curves.cpp` (it returns polylines,
   and the renderer handles width, glow and colour) or as a function in
   `kFieldFS` in `Shaders.h` (per-pixel). Field models receive the spectrum and
   waveform through `audioTex`, plus all scalar audio features as uniforms.
