# CORE//DRUMACHINE — VST3 development build

Original product concept and design: **Edgars Dzenis**.

CORE//DRUMACHINE is a JUCE/C++ drum sampler plugin for Windows and Bitwig Studio. This branch contains the first implementation milestone, not the complete Atlas-style product vision.

## Implemented in this milestone
- Standalone 64-bit VST3 instrument target.
- 16 selectable drum pads.
- MIDI note triggering: notes 36–51 map to pads 1–16.
- WAV, AIFF, FLAC and other formats supported by JUCE basic audio formats.
- Folder selection and recursive sample listing.
- Sample assignment to the selected pad and immediate audition.
- Per-pad sample file paths are stored in plugin state and existing files are reloaded when the DAW restores the project.
- 4-lane, 16-step sequencer with host transport/PPQ synchronization.
- Master level control and plugin state persistence for basic settings/library folder.
- Dark graphite interface with orange accents.

## CORE//DRUMACHINE PRO architecture

The complete integrated PRO product specification, including the Nerve-inspired workflow concepts and modular drum modulation design, is maintained in [PRO_SPEC.md](PRO_SPEC.md). It distinguishes current implementation from planned work.

## CORE//DRUMACHINE PRO roadmap
The PRO architecture is planned as one integrated instrument:
- Advanced Sample Editor: multi-layer pads, slicing, transient tools, start/end/loop, reverse, pitch and envelopes.
- Advanced Sequencer: variable step lengths, polyrhythm, Euclidean generation, probability, ratchets, groove and pattern chains.
- PRO FX Rack: per-pad inserts, group buses, sends and master processing.
- Smart Sample Engine: indexed multi-folder library, similarity map and kit generation based on measurable audio features.
- Modulation Engine: per-pad LFO routing to amplitude, pitch or pan; envelope, step, random and macro sources are planned extensions.
- Modular techno workflow: audio/control routing between drum voices, modulation sources, buses and effects, with visual patching planned.

### Implemented PRO foundation in this update
- Per-pad LFO with adjustable rate (0.05–20 Hz) and depth.
- Selectable LFO destinations: amplitude, pitch or stereo pan.
- Dedicated pad modulation controls in the selected-pad panel.
- Six selectable LFO waveforms per pad: sine, triangle, saw up/down, square and deterministic sample-and-hold; each pad's shape is saved in DAW state.
- Per-pad sample pitch control (-24 to +24 semitones) and reverse playback, both stored in DAW state.
- Modulation settings are independently adjustable for each pad.

## Current limitations
This is the first functional foundation. The full Atlas-inspired 2D sample map, drag-and-drop, waveform editor, per-pad envelopes/filters, pattern bank, MIDI export, advanced groove controls, multi-effects rack, kit/preset file management and full library indexing are planned follow-up milestones. The current sequencer has four lanes assigned to pads 1, 3, 7 and 9.

## Build on Windows 11
Requirements:
- Visual Studio 2022 with Desktop development with C++.
- CMake 3.22+ and Git.
- Internet access for the first JUCE 8.0.10 download.

From this directory:
```powershell
cmake -S . -B build -A x64
cmake --build build --config Release --target CORE_DRUMACHINE_VST3 --parallel
```

Expected VST3 bundle:
```
build/CORE_DRUMACHINE_artefacts/Release/VST3/
```

Open the VST3 in Bitwig Studio as an instrument, create an instrument track, and send MIDI notes 36–51 to trigger the pads. Start the DAW transport to run the sequencer.

## Product direction
The intended full interface combines a sample browser, Atlas-inspired visual sample map, compact 4×4 pad grid, selected-pad editing panel, step sequencer, and master FX in one organized window. This first milestone establishes the plugin/audio foundation; it does not claim those future features are already complete.


### UI update — 2026-12-22
- Pad selection now refreshes immediately: the selected pad highlight and loaded sample labels update without reopening or resizing the plugin.


Build note: corrected escaped newline syntax in the pad-selection UI source.

PRO milestone CI validation trigger.

Modulation state persistence included in this validation build.


### Sample preview and state-safety update
- Waveform peaks are calculated when a sample is loaded and published through atomic preview values, so the editor no longer scans live playback buffers while painting.
- Sample labels, library-folder state and sample-path snapshots are guarded during updates; replaced sample buffers are retired after leaving the critical section.


### Advanced sequencer foundation
- Four sequencer lanes have independent pattern lengths (1–16 steps; UI presets 4/8/12/16).
- Individual steps store probability and velocity, editable from the selected-step controls.
- Probability decisions use a deterministic per-step hash so the audio callback does not call a global random generator.
- Lane lengths, enabled steps, probability and velocity are stored in the DAW project state.
- Audio rendering and pad triggering use a non-blocking critical-section attempt; if sample/state work briefly owns the voice lock, the callback skips that block/trigger rather than waiting on the audio thread.


Sequencer implementation validation trigger.


LFO waveform validation trigger.


Pitch and reverse playback validation trigger.
