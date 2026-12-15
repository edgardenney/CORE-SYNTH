# CORE//SYNTH v0.1

**Hybrid Digital-Analog Synthesizer**  
Original concept and product design: **Edgars Dzenis**

CORE//SYNTH is an original JUCE/C++ VST3 instrument project. Version 0.1 is the first development foundation.

## Current implementation

The VST3 editor factory is implemented in `PluginProcessor.cpp` and creates the JUCE editor class used by the plug-in.

- Windows VST3 instrument target.
- MIDI-triggered polyphonic sine oscillator.
- Up to 8 layered/detuned oscillator instances.
- Master level and detune controls.
- ADSR envelope controls.
- Live output oscilloscope.
- Save/load user presets (`.coresynthpreset`).
- Plugin state persistence through the DAW.
- About screen with creator attribution.

This is a working starter instrument, not the complete product vision. Sampler, wavetable, granular synthesis, modulation matrix, expanded effects rack, independent oscillator engines and factory preset library are future milestones.

## Repository layout

The four JUCE source files currently live in the repository root. `CMakeLists.txt` is configured for that layout.

```text
CORE-SYNTH/
├── .github/workflows/build-windows.yml
├── PluginProcessor.h
├── PluginProcessor.cpp
├── PluginEditor.h
├── PluginEditor.cpp
├── CMakeLists.txt
├── README.md
└── .gitignore
```

## Build locally on Windows

Requirements:
- Visual Studio 2022 with **Desktop development with C++**.
- CMake 3.22 or newer.
- Git.
- Internet access for the first JUCE download.

Open PowerShell in the repository folder and run:

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release --target CORE_SYNTH_VST3 --parallel
```

The VST3 bundle is generated inside:

```text
build/CORE_SYNTH_artefacts/Release/VST3/
```

## Automatic GitHub build

The workflow is located at `.github/workflows/build-windows.yml`. It:
1. Runs on pushes to `main` when C++ or CMake files change.
2. Runs on pull requests targeting `main`.
3. Can also be started manually from **GitHub → Actions**.
4. Configures a Windows x64 build with CMake.
5. Builds the `CORE_SYNTH_VST3` target.
6. Verifies that a VST3 bundle exists.
7. Uploads the VST3 bundle as a downloadable workflow artifact for 30 days.

Open **Actions**, select **Build CORE//SYNTH VST3 (Windows)**, open a successful run, and download **CORE-SYNTH-Windows-x64-VST3**.

## Test in Bitwig

1. Download and extract the workflow artifact.
2. Copy the generated `.vst3` bundle into the Windows VST3 plug-in folder:
   `C:\\Program Files\\Common Files\\VST3`
3. Restart or rescan plug-ins in Bitwig.
4. Add CORE SYNTH to an instrument track and send MIDI notes.

## Presets

Use **SAVE PRESET** and **LOAD PRESET** in the plugin. The DAW also stores/restores plugin state through the standard VST3 state mechanism.

## Product identity

CORE//SYNTH  
HYBRID DIGITAL-ANALOG SYNTHESIZER  
Created by: EDGARS DZENIS  
Original Concept & Product Design: Edgars Dzenis

Built for sound exploration. Designed for the underground.
