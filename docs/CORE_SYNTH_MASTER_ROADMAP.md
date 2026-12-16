# CORE//SYNTH — Master Product & Engineering Roadmap

**Product direction:** an original hybrid sound-design instrument for progressive techno, melodic/progressive house, hypnotic techno and ambient. It is designed for both studio production in a DAW (first target: Bitwig on Windows) and live/DJ performance. CORE//SYNTH is an instrument, not a DAW replacement.

This document is the implementation contract for the product vision. A feature listed here is a target until its implementation, UI, serialization, tests and host behaviour are verified. A module existing in the source tree does not by itself mean the feature is integrated or production-ready.

## Product principles

- Original CORE//SYNTH visual identity: restrained industrial surfaces, tactile controls, clear labels and values. Do not copy another synth's layout or branding.
- Hybrid sound design with internal signal routing; patch cables are not required. Provide an optional readable Signal Topography view.
- Stable VST3 first on Windows x64; Bitwig is the first host validation target. CLAP and standalone follow after the shared engine is stable.
- Presets and automation must remain backward-compatible. Keep stable parameter IDs and versioned state migration.
- Real-time audio safety is mandatory: no allocation, locks, file I/O, network calls or AI inference in the audio callback. Preallocate bounded resources and publish configuration safely at block boundaries.
- Every major module needs tests, CPU profiling, finite-value protection and documented limitations.

## Target instrument architecture

### 1. Hybrid sound engines

Target independent engine modules with shared voice, modulation and routing contracts:

1. Virtual Analog — classic waveforms, pulse width, hard sync, phase, drift and unison.
2. Wavetable — import/edit tables, frame morph, scanning, spectral tables and table generation.
3. Sample / Multisample — drag-and-drop, root note, zones, velocity layers, loop and start position.
4. Granular — grain size, density, position, pitch, spray, jitter, window and stereo spread.
5. FM / PM — operator matrix, ratios, feedback, envelopes and algorithm presets.
6. Additive / Spectral — harmonic partial editor, spectral resynthesis tools and freeze/blur.
7. Phase Distortion — shape controls and animated phase curves.
8. Resonator / Physical Modelling — tuned resonators, excitation and damping.

Also provide sub oscillator, noise generator and audio-rate AM/ring modulation. Each engine must expose consistent gain, pan, enable, solo and modulation destinations. Do not combine unrelated sources into one ambiguous layer. The five-layer mixer is a foundation; evolve it into a documented source-bus architecture with explicit source mapping.

### 2. Oscillator and generator controls

- Four primary generator slots initially, with an extensible engine interface.
- Waveform/table display and editable wavetable frames.
- Hard sync, phase offset, FM/PM/AM and ring modulation routing.
- Up to 16-voice unison with detune, stereo spread and blend; implement CPU-safe limits.
- Per-generator sub/noise options, scope and level/pan controls.
- Clear engine selection, source status and signal-flow feedback.
- Smoothing and anti-aliasing for discontinuous or high-frequency operations.

### 3. Modulation system

- ADSR/DAHDSR envelopes and multiple MSEG lanes.
- 8–12 LFO lanes with tempo sync, phase, shape, fade and retrigger modes.
- Modulation matrix with source, destination, amount, polarity, curve and per-voice/global mode.
- Macros 1–8, velocity, key tracking, pitch wheel, mod wheel, aftertouch and MPE where host support permits.
- Sample-and-hold, deterministic random and bounded chaos sources.
- Audio-rate modulation only where aliasing and CPU cost are controlled.
- Modulation visualizer showing active routes and modulation depth.

### 4. Effects catalogue (target 50 effects)

The catalogue is a product target, not a claim that all 50 effects are currently implemented. Build reusable DSP primitives and add effects in tested groups.

**Filters / resonance**
1. Analog Ladder
2. OTA
3. State Variable
4. Comb
5. Formant
6. Phaser Filter
7. Morphing Filter
8. Resonator

**Distortion / harmonics**
9. Soft Clip
10. Hard Clip
11. Tube Saturation
12. Tape Saturation
13. Wavefolder
14. Bit Crusher
15. Sample Rate Reducer
16. Multiband Distortion

**Dynamics**
17. Compressor
18. Multiband Compressor
19. Transient Shaper
20. Limiter
21. Gate / Expander
22. Sidechain Compressor

**Modulation**
23. Chorus
24. Dimension
25. Flanger
26. Phaser
27. Tremolo
28. Auto Pan
29. Ring Modulator
30. Frequency Shifter

**Time / space**
31. Stereo Delay
32. Ping Pong Delay
33. Tape Echo
34. Diffusion Delay
35. Algorithmic Reverb
36. Convolution Reverb
37. Shimmer Reverb

**Spectral / spatial**
38. Spectral Freeze
39. Spectral Blur
40. Spectral Shift
41. Granular Delay
42. Stereo Widener
43. Mid / Side Processor
44. 3D Stereo Panner

**Utility / mastering**
45. Parametric EQ
46. Tilt EQ
47. DC Filter
48. Utility Gain
49. Auto Filter
50. Multiband Stereo Control

Rack target: eight active slots initially, serial and parallel routing, reorder, per-slot bypass/mix, input/output gain, wet/dry, latency reporting and safe preset recall. Effects must be oversampled where needed, smoothed, finite-safe and benchmarked. Do not add a catalogue entry until its DSP and tests are real.

### 5. Sequencer and performance generation

- Host-synchronised arpeggiator and 16/32/64-step sequencer.
- Euclidean patterns, probability, ratchets, conditional steps, swing and groove.
- Note length, gate, velocity, per-step modulation and pattern chaining.
- Chord generator, scale lock and progressive melodic/rhythm tools.
- MIDI drag/export where feasible; host transport and tempo sync.
- Pattern randomisation must be constrained, repeatable and undoable.

### 6. Sample Lab

- Drag-and-drop import with file validation and clear error feedback.
- Waveform, transient detection, slice markers, loop/reverse and start/end editing.
- Pitch shift and time stretch in a worker thread, never in the audio callback.
- Sample-to-granular and sample-to-wavetable workflows.
- Multisample zones, root-note mapping and velocity layers.
- Browser with tags, favourites, audition and metadata.
- Asset references and preset portability must be handled explicitly.

### 7. AI-assisted sound design (optional)

- Text-to-patch suggestions, semantic preset search and controlled variation.
- Audio-reference analysis may suggest parameters; do not promise exact sound cloning.
- Explain every proposed change, provide A/B, undo and user approval.
- Prefer local/offline operation where technically practical. The synth must remain fully usable with AI disabled and without an internet connection.
- No AI inference or network activity in the real-time audio callback. Respect sample/preset ownership and licenses.

### 8. Signal Topography and visual analysis

- Interactive signal-flow map for generators, buses, modulation and effects.
- Optional cable-free routing editor; connections are internal and clearly visible.
- Oscilloscope, spectrum analyser, spectrogram and vectorscope.
- Voice activity, CPU/load meter, modulation activity and output peak/RMS.
- Visuals must be useful at normal plugin sizes and scale for high-DPI screens.

### 9. Live / DJ mode

- Dedicated performance layout with 8 macros and XY pad.
- Scene morph and preset morph with safe parameter interpolation.
- Beat sync, MIDI Learn/CC, MIDI clock and host sync.
- Performance sequencer, momentary effects and preset snapshots.
- CPU Safe Mode that limits voices, grains and expensive effects without changing saved patches.
- Test controller mapping and automation in Bitwig before claiming live readiness.

### 10. Presets, UX and delivery

Pages: PLAY, GENERATORS, MODULATION, SEQUENCER, FX, SAMPLE, PRESETS and SYSTEM.

- Search, tags, favourites, categories, A/B compare and undo/redo.
- Factory and user preset management, versioned serialization and migration tests.
- Stable automation IDs; no breaking renames without migration.
- Installer/package validation, clear version/build metadata and user documentation.
- Windows x64 VST3 and Bitwig validation first. CLAP, standalone, macOS and Linux are subsequent targets.

## Current repository baseline and verified status

### Compatibility correction — oscillator engine automation
- The original `osc*_engine` parameter retains its 0–3 range so existing host automation and sessions remain compatible.
- FM and Phase Distortion are selected through a separate `osc*_engine_ext` parameter; the editor presents a single six-item selector and synchronizes the two parameters.
- Factory preset loading resets the extension selector to its default, preventing stale extended-engine state from leaking between presets.
- A regression assertion protects the original normalized automation contract.

### Newly added implementation milestone — Phase Distortion
- Added a selectable phase-distortion oscillator mode to all four oscillator lanes.
- Added per-oscillator PD Shape host parameter and a dedicated control in the oscillator editor.
- Added four internal waveform evaluations per host sample to reduce high-frequency folding; this is a basic oversampled phase-distortion core, not a fully band-limited solution.
- Added deterministic, finite-output, signal-energy and shape-response regression tests.
- Windows CI and Bitwig validation are pending for the current branch head.

### Newly added implementation milestone — two-operator FM
- A selectable FM (2-op) oscillator mode is now wired into the four oscillator voices.
- Per-oscillator FM ratio, index and feedback parameters are exposed to host automation and the editor.
- The FM DSP uses a fixed four-times oversampled, allocation-free render path with bounded parameter handling and deterministic per-voice state.
- Dedicated regression tests cover deterministic output, finite output, non-silent operation and invalid/Nyquist input handling.
- Windows CI must pass on the current branch before this milestone is considered validated; higher oversampling, spectral quality evaluation and Bitwig testing remain outstanding.

At the time this roadmap was added:
- A five-layer stereo mixer foundation is present on the integration candidate branch, with gain/pan/enabled/solo parameters and regression tests.
- Existing code also contains analog, wavetable, sample and granular foundations; modulation/MSEG foundations; and an eight-slot effects rack with a subset of effects.
- The current effects core itself documents important limitations (for example no built-in smoothing/oversampling for some processing paths). The 50-effect catalogue above is not implemented yet.
- Windows x64 VST3 build, audio tests, editor screenshot generation and bundle verification passed in GitHub Actions for commit `b851e9b9eea10bef949a34a9d96c850f5c513993`.
- This CI result does not prove that the plugin has been installed and played inside Bitwig. Host validation remains outstanding.


### Spectral Engine — streaming integration milestone (CI pending)

- Added a fixed-size 1024-point radix-2 FFT processor with preallocated per-instance storage, spectral freeze, neighbouring-bin blur, semitone shift and dry/wet mix.
- Added a streaming stereo STFT wrapper with a sqrt-Hann window, 256-sample hop, overlap-add normalization and a fixed 1024-sample reported host latency (about 21.3 ms at 48 kHz).
- Integrated the processor after voice rendering and before the legacy FX chain. A dedicated SPECTRAL page exposes Freeze, Blur, Shift and Wet Mix; the Wet Mix defaults to zero.
- Audio processing uses fixed-size arrays and no dynamic allocation or locks in the streaming callback. The zero-wet path skips FFT work while retaining the fixed reported latency.
- Standalone DSP tests cover irregular block sizes, stereo independence, mono fallback, in-place buffers and latency-aligned identity. Plugin and editor integration tests cover parameter registration, host latency and UI attachment.
- The implementation is now a **post-synth spectral processor**, not yet a per-oscillator selectable engine. CPU profiling, Windows CI completion and Bitwig playback/automation validation remain outstanding.
\n## Implementation order and exit criteria

### Phase 0 — Stabilise integration
- Review five-layer routing and source mapping.
- Remove audio-thread allocations and unsafe cross-thread configuration.
- Add visible layer enable/solo controls and confirm automation/state restore.
- Review screenshots and editor scaling.
- Exit: Windows CI passes; no known real-time safety regressions; Bitwig smoke test documented.

### Phase 1 — Hybrid engine core
- Formal engine interface, independent source buses and explicit source ownership.
- Complete oscillator controls and per-engine modulation destinations.
- Exit: engine-level DSP tests, stable preset migration, CPU benchmarks.

### Phase 2 — Effects expansion
- Add effects in categories, beginning with core filters, saturation, dynamics and delay/reverb.
- Add oversampling, parameter smoothing, parallel routing and latency accounting.
- Exit: every shipped effect has unit/regression tests and documented CPU/latency cost.

### Phase 3 — Modulation and sequencer
- Integrate MSEG/LFO/modulation matrix with stable parameter IDs.
- HALO-16 now adds forward/reverse/ping-pong/random traversal, swing, probability and ratchet pulses with an audible ratchet gate accent.
- The dedicated PERFORM page exposes direction, swing, ratchet and probability controls while retaining the original MODULAR page and parameter IDs.
- Remaining: host-synced independent arp, Euclidean pattern generation, per-step probability/velocity, transport start/stop and MIDI/transport tests.
- Exit: MIDI/transport tests and DAW automation verification.

### Phase 4 — Sample Lab
- Import/edit workflow, worker-thread processing, multisample mapping and portable asset references.
- Exit: sample lifecycle, large-file, missing-file and preset recall tests.

### Phase 5 — UI / Signal Topography / Live
- Build the unique multi-page interface and visual analysis.
- Add Live Mode and controller mapping.
- Exit: screenshot review at multiple sizes, accessibility/legibility review and Bitwig controller tests.

### Phase 6 — AI assistance
- Optional local assistant and explainable patch suggestions.
- Exit: offline fallback, deterministic tests and proof that no AI work runs on the audio thread.

### Phase 7 — Release readiness
- Windows installer, signed/reproducible build where possible, documentation, factory preset library and regression suite.
- Exit: clean install, Bitwig validation, CPU/stability test matrix and release notes.

## Definition of done for every feature

A feature is complete only when all applicable items are true:
1. DSP/logic is implemented and connected to the plugin.
2. Parameters have stable IDs, automation and saved-state support.
3. UI exposes the feature clearly, with meaningful values and feedback.
4. Unit/regression tests cover normal, boundary and invalid inputs.
5. Real-time safety and CPU cost have been reviewed.
6. Windows build passes and the feature is checked in Bitwig where host behaviour matters.
7. Documentation describes what is supported and what remains limited.
