# AURA FIELD

**Fluid Spectral Pocket Visualizer & Intelligent VST3/AU Sub-Host (JUCE 8)**

> 楽曲の「隙間（ミッシング・ポケット）」を発光流体シェーダーの「黒い重力渦」として可視化し、ユーザーの手持ちVST3/AU音源（Vital, Serum, Diva 等）を内部ホストしてコード進行に合わせた自動演奏＋オートバンドパスEQ＋ダッキングで補完するプラグインです。

---

## Key Features

1. **Eye-Candy WebGL Fluid UI (`JUCE 8 WebBrowserComponent`)**
   - GPU-accelerated Navier-Stokes fluid shader (`Resources/ui/fluid.js`) driven at 60fps by real-time 4-band audio energy.
   - Missing frequency pockets appear as a **Dark Gravity Vortex** pulling nearby luminous fluid inward.
   - Standalone browser preview mode: open `Resources/ui/index.html` via any static HTTP server to preview the UI immediately without building C++.

2. **4-Zone Missing Pocket Analyzer (`Source/AnalyzerEngine.*`)**
   - Evaluates Mid/Side energy against Genre Target Profiles (`Electronic`, `Pop / R&B`, `Rock`, `Lo-Fi`, `Cinematic`):
     - **Sub Foundation** (`20 - 80 Hz`, Mid)
     - **Warmth & Body** (`150 - 500 Hz`, Mid & Side)
     - **Presence & Lead** (`1k - 4k Hz`, Mid)
     - **Air & Shimmer** (`6k - 16k Hz`, Side)
   - Computes spectral flux & RMS envelope to distinguish **Sustain needed** (Pad / Strings / Atmosphere) vs **Transient needed** (Pluck / Arp / Keys).
   - Real-time 12-bin chromagram + template chord detection, plus automatic **DAW MIDI Sidechain** override when MIDI notes are routed to the plugin.

3. **Owned Plugin Scanner & Auto-Filler Sub-Host (`Source/SubHostManager.*`)**
   - Background `juce::PluginDirectoryScanner` for VST3 (and AU on macOS).
   - Curated 100-plugin tag dictionary (`Resources/plugin_dictionary.json`) matching owned synths to the active missing pocket.
   - Click any recommended synth to instantiate it internally, auto-voice chords into the missing band's octave range, apply **Auto-Pocket Bandpass EQ** (`juce::dsp::StateVariableTPTFilter`), and apply **Dynamic Ducking** so the added layer blooms into gaps without clashing with the main mix.

---

## Project Structure

```text
aura-field/
├── CMakeLists.txt                   # JUCE 8 CMake plugin build (VST3 / AU / Standalone)
├── LICENSE                          # MIT License
├── README.md
├── docs/
│   └── DESIGN.md                    # Master architecture & milestone specification
├── Resources/
│   ├── plugin_dictionary.json       # 100-plugin characteristic tag dictionary
│   └── ui/
│       ├── index.html               # HUD + WebGL canvas
│       ├── style.css                # Glassmorphic dark HUD styling
│       ├── fluid.js                 # WebGL Navier-Stokes fluid + Gravity Vortex shader
│       └── app.js                   # JUCE 8 bridge + standalone Demo Mode
└── Source/
    ├── PluginProcessor.h / .cpp     # AudioProcessor, APVTS parameters, dry/wet mix
    ├── PluginEditor.h / .cpp        # JUCE 8 WebBrowserComponent + 60fps event bridge
    ├── AnalyzerEngine.h / .cpp      # 4-zone M/S pocket detection & chord tracker
    └── SubHostManager.h / .cpp      # VST3/AU scanner, sub-host, bandpass EQ, ducking
```

---

## Build Instructions

### Prerequisites
- **CMake** >= 3.22
- **C++17** compiler (Xcode / Clang on macOS, MSVC 2022 on Windows, GCC/Clang on Linux)
- Internet access on first configure (or pass `-DJUCE_DIR=/path/to/JUCE`)

### Configure & Build (MIT-Clean Default)

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

Built targets will appear under `build/AuraField_artefacts/Release/` (`VST3`, `Standalone`, and `AU` on macOS).

### Optional GPL-3.0 Analyzer Mode
If you want to compile with `adamstark/Gist` and `adamstark/Chord-Detector-and-Chromagram` directly (note: both upstream repositories are **GPL-3.0**), configure with:

```bash
cmake -B build -DAURA_USE_GPL_ANALYZERS=ON
```

By default (`AURA_USE_GPL_ANALYZERS=OFF`), `AnalyzerEngine` uses built-in MIT-licensed JUCE `juce::dsp::FFT` DSP so commercial builds have zero GPL dependencies.

---

## Licensing Notes

| Component | License | Notes |
| :--- | :--- | :--- |
| **AURA FIELD Source & UI** | **MIT** | Original code & WebGL fluid shader (`fluid.js`) |
| **JUCE 8** | Personal / Commercial | Free Starter tier up to \$20k annual revenue |
| **WebGL-Fluid-Simulation** *(inspiration)* | **MIT** | PavelDoGreat |
| **Gist / Chord-Detector** *(optional flag)* | **GPL-3.0** | Disabled by default (`AURA_USE_GPL_ANALYZERS=OFF`) |
