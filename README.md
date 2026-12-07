# CORE//SYNTH v0.1

**Hybrid Digital-Analog Synthesizer**  
Original concept and product design: **Edgars Dzenis**

CORE//SYNTH is an original JUCE/C++ VST3 instrument project. Version 0.1 is the first development foundation.

## Implemented in v0.1

- VST3 instrument target for Windows.
- MIDI-triggered polyphonic sine oscillator.
- Up to 8 layered/detuned oscillator instances controlled by `ADD OSC` and `REMOVE OSC`.
- Master level and detune controls.
- ADSR envelope controls.
- Live output oscilloscope.
- Save/load user presets (`.coresynthpreset`) using JUCE ValueTree XML.
- Plugin state persistence through the DAW.
- About screen with creator attribution.
- GitHub Actions workflow for Windows VST3 builds.

## Important scope notes

This is a working starter instrument, not the complete CORE//SYNTH vision yet. The sampler, wavetable, granular engine, AI sound generator, 30-effect rack, oscillator-specific panels and 100 factory presets are future milestones. The current oscillator rack controls up to eight layered sine oscillators; it does not yet expose independent waveform engines per slot.

## Build on GitHub

1. Create a GitHub repository named `CORE-SYNTH`.
2. Upload/push the contents of this folder to the repository's `main` branch.
3. Open **Actions**.
4. Select **Build CORE//SYNTH VST3 (Windows)**.
5. Press **Run workflow** (or push a commit to `main`).
6. When the workflow succeeds, open the run and download the artifact named `CORE-SYNTH-v0.1-Windows-VST3`.

The artifact contains the VST3 bundle built by GitHub Actions.

## Build locally on Windows

Requirements:
- Visual Studio 2022 with Desktop development with C++.
- CMake 3.22 or newer.
- Git.
- Internet access for the first JUCE download.

From the project root:

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release --target CORE_SYNTH_VST3 --parallel
```

The VST3 bundle is expected under:

```text
build/CORE_SYNTH_artefacts/Release/VST3/
```

## DAW testing

Test the generated VST3 in a compatible DAW such as Bitwig Studio, Reaper, Cubase, Ableton Live or FL Studio. Load it as an instrument track and send MIDI notes to hear the oscillator.

## Presets

Use **SAVE PRESET** and **LOAD PRESET** in the plugin. The preset stores the current parameter state. The DAW also stores/restores the plugin state through the standard VST3 state mechanism.

## Repository layout

```text
CORE-SYNTH/
├── .github/workflows/build-windows.yml
├── Source/
│   ├── PluginProcessor.h
│   ├── PluginProcessor.cpp
│   ├── PluginEditor.h
│   └── PluginEditor.cpp
├── CMakeLists.txt
├── README.md
└── .gitignore
```

## Product identity

CORE//SYNTH  
HYBRID DIGITAL-ANALOG SYNTHESIZER  
Created by: EDGARS DZENIS  
Original Concept & Product Design: Edgars Dzenis

Built for sound exploration. Designed for the underground.
