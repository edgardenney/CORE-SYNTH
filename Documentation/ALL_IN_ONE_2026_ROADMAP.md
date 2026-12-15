# CORE//SYNTH — All-in-One Product Roadmap (2026)

**Status:** product direction and staged engineering roadmap. This document does not claim that listed features are implemented. It is based on a review of the current development branch, the existing architecture/technical/test reports, and current 2025–2026 instrument and plugin trends.

## Product vision

CORE//SYNTH is a distinctive hybrid instrument and sound-design workstation for progressive techno, melodic/progressive house, hypnotic techno, ambient and live performance. It should cover the complete instrument-level workflow: generate, sample, transform, sequence, modulate, process, perform and save sounds in one coherent environment.

"All-in-one" means a complete instrument and sound-design environment inside a plug-in, plus a future standalone performance host. It does **not** mean pretending to replace a full DAW's multitrack arrangement, recording and mastering workflow.

## Product principles

- Original industrial interface: signal-topography visual language, not a clone of another synth.
- Immediate workflow first; deep editing remains available without forcing every user through menus.
- Modular internal signal routing, with optional visual routing view; no mandatory virtual patch cables.
- Stable host automation, versioned presets, deterministic recall and backward-compatible state migration.
- Real-time safe DSP: no allocation, locks, file access or model inference on the audio thread.
- Performance-aware quality modes and clear CPU/latency reporting.
- No feature is considered complete until its DSP, GUI, automation, state, tests and host behavior agree.

## 1. Sound-generation engines

One common engine interface, with four bounded generator lanes per voice initially. Each lane selects an engine; engines do not all run simultaneously by default.

1. Virtual analog: band-limited oscillators, PWM, sync, sub, noise, drift, unison and nonlinear character.
2. Wavetable: user import/create/edit, frame morphing, warp modes, mipmapped anti-aliasing and safe live table replacement.
3. Sample: one-shot/loop, reverse, start/end, loop crossfade, rate/pitch, transient-aware slicing and modulation.
4. Multisample: key/velocity zones, round-robin, root-note mapping and SFZ import/export where feasible.
5. Granular: bounded grain pool, position/size/density/jitter, pitch, direction, envelope, freeze and scan modes.
6. Spectral: harmonic/additive resynthesis first; FFT/STFT freeze, spectral smear, partial editing and resynthesis as a later latency-reported mode.
7. Digital: FM/phase modulation, operator algorithms, feedback with bounded stability, AM/ring modulation and phase distortion.
8. Additive and noise generators: harmonic partial editor, inharmonic partials, spectral tilt and noise colors.
9. Physical-modeling research lane: resonator/string/plate/pipe models as optional later engines, only after CPU and musical-value evaluation.
10. Cross-engine interaction: audio-rate modulation, ring/FM cross-modulation and morphing between compatible engine states, with anti-aliasing tests.

## 2. Modulation and expression

- Multi-stage envelopes and MSEG with editable curves, loop/sustain modes and tempo sync.
- Multiple LFOs: free, tempo-synced, one-shot, step, random, sample-and-hold and custom-drawn shapes.
- Per-voice and per-note modulation, velocity, key tracking, aftertouch, poly-aftertouch and MPE expression.
- Macro system with named, perceptual controls and visible destination/range feedback.
- Modulation matrix with source/destination search, depth, polarity, curve, smoothing and route visualization.
- Audio-rate modulation where computationally practical; clear distinction between audio-rate and control-rate routes.
- Deterministic random seeds and repeatable generative modulation.
- MIDI 2.0 support designed as a future-capable event layer; implement only where the framework/host path exposes reliable support.

## 3. Sequencing and musical tools

- Tempo-synced arpeggiator with pattern, octave, gate, swing, latch and probability.
- Piano-roll-style note/clip sequencer for short instrument patterns.
- Step sequencer with ratchets, ties, accents, probability, conditionals and per-step modulation.
- Euclidean rhythm generator, polyrhythm/phase patterns and generative variation.
- Chord, scale and key tools; chord memory and voicing controls.
- Groove templates, humanization and swing.
- Host transport sync and MIDI export/drag-out where supported.
- Sequencer is an instrument performance tool, not a full DAW arranger.

## 4. Effects and routing

Target a catalog of approximately 50 effect types, but expose a bounded rack of up to eight active slots initially. Every effect must have real DSP, correct parameter mapping and tests before appearing as a selectable feature.

Effect families:
- Filters: analog-style, state-variable, ladder-inspired, comb, formant, vowel, resonant, morphing and multiband.
- Saturation: soft/hard clip, waveshaper, tape-inspired, tube-inspired, foldback, bit reduction and sample-rate reduction.
- Dynamics: compressor, multiband compressor, limiter, transient shaper, gate, expander and sidechain envelope follower.
- Time: tempo delay, multi-tap, ping-pong, tape-style modulation, granular delay and freeze.
- Space: algorithmic reverb, convolution reverb, shimmer, gated and reverse reverb.
- Modulation: chorus, flanger, phaser, ensemble, tremolo, auto-pan and rotary.
- Spectral/spatial: spectral blur, spectral freeze, resonator, frequency shifter, stereo width, mid/side and binaural utilities.
- Utility: EQ, tilt EQ, utility gain, DC blocker, mono maker, analyser and metering.

Rack requirements: serial/parallel/split routing, per-slot bypass, wet/dry, input/output trim, reorder, latency reporting, oversampling options and presetable rack chains. CPU-heavy effects must offer quality modes.

## 5. Sample and sound-design workflow

- Drag-and-drop audio import with waveform, transient and loop-point editing.
- Sample slicing and automatic transient detection.
- Time-stretch and pitch-shift modes with quality/latency choices.
- Sample-to-granular and sample-to-spectral workflows.
- Multisample mapping and SFZ compatibility.
- User library with tags, favorites, ratings, audition and duplicate detection.
- Preset browser with sound categories, macro preview, tags, search and versioned metadata.
- Factory content must be original or appropriately licensed.

## 6. AI-assisted sound design (optional, non-blocking)

AI is an assistive layer, never a dependency for basic synthesis or offline recall.

- Text-to-patch: describe a sound and receive an editable parameter proposal.
- Audio-reference-to-patch: analyse a supplied reference and propose a reproducible starting patch.
- Preset semantic search and similarity recommendations.
- Sample tagging, transient suggestions and macro assignment suggestions.
- Variation generation with controllable intensity and deterministic seed.
- Explainable suggestions: show which parameters changed and allow A/B/undo.
- Prefer local/offline inference where practical; any cloud service must be opt-in, disclosed and isolated from audio processing.
- No claim of exact sound reconstruction; user remains in control and all generated patches remain editable.

## 7. Interface and performance design

- Unique CORE//SYNTH signal-topography design language: restrained graphite surfaces, functional contrast, tactile controls and precise typography.
- Main pages: PLAY, GENERATORS, MODULATION, SEQUENCER, FX, SAMPLE, PRESETS and SYSTEM.
- Main overview shows active signal path, per-lane activity, gain staging, CPU and output meters.
- Oscilloscope, spectrum, spectrogram, stereo vectorscope and modulation previews.
- Context-sensitive controls, searchable parameters, typed value entry, units, reset and keyboard accessibility.
- Resizable and DPI-aware layout; multitouch-ready controls and optional compact/live performance layout.
- High contrast and color-independent state indicators.
- Avoid excessive animation; visualizers must be throttled and never block DSP.

## 8. Host, controller and platform strategy

Priority order:
1. Windows x64 VST3 for Bitwig Studio validation.
2. CLAP build for compatible hosts, with Bitwig as a key target.
3. Standalone Windows instrument/performance application.
4. Linux VST3/CLAP and macOS builds after shared-core stability.
5. AU/AAX only if user demand and licensing/toolchain costs justify them.

Support host tempo/transport, automation, preset/state recall, MIDI learn, MIDI CC, MPE where exposed, polyphonic expression, sidechain input and multi-output buses where useful. Keep parameter IDs stable. Do not promise MIDI 2.0 or a plug-in format until the actual host/framework path is tested.

## 9. DSP quality, safety and performance

- No allocations, blocking locks, file I/O, network calls or AI inference in the audio callback.
- Preallocate voices, grain pools, tables, FFT buffers and effect state.
- Immutable assets built off-thread and swapped through bounded handoff.
- Oversampling for nonlinear processing; anti-alias tests for oscillators and digital engines.
- Parameter smoothing and denormal protection.
- Finite-value validation, safe feedback limits and hostile-file handling.
- Quality profiles: ECO / NORMAL / HIGH, with explicit CPU and latency trade-offs.
- Benchmarks at maximum configured voices, lanes, modulation routes, grains and effects.
- State/preset schema versioning, migration tests and crash-safe save behavior.

## 10. Delivery phases

**Phase A — Stabilize the actual baseline**
- Reconcile open PRs and select one canonical integration branch.
- Inventory parameter IDs and preset/state compatibility.
- Verify current DSP and editor claims against source.
- Run Windows and Linux CI; run plugin validation; test in Bitwig manually.
- Record CPU, latency and audio-regression baselines.

**Phase B — Core instrument**
- Complete generator-lane abstraction and five-layer mix/routing.
- Finish analog and digital engines; implement spectral additive engine.
- Connect MSEG and modulation routes to real parameters and UI.
- Complete versioned preset/state architecture.

**Phase C — Modern synthesis**
- Wavetable editor/import and mipmapping.
- Sample/multisample editor and slicing.
- Granular engine with bounded resources.
- Spectral processing with reported latency.
- Cross-modulation and per-note expression.

**Phase D — Performance and production**
- Arpeggiator, clip/step sequencer, Euclidean/probability tools.
- FX rack routing, expanded effect catalog and sidechain.
- Preset library, macro workflows and live-performance page.

**Phase E — Intelligent assistance and ecosystem**
- Optional AI patch/search assistance.
- Standalone app, controller mappings and expanded formats/platforms.
- Public preset/content ecosystem after license and compatibility review.

## Current repository reality and immediate next actions

The repository's public `main` branch is still the small starter project. The advanced synth work is on the `edgardenney-editor-screenshot-ci` development branch and open PR #2. The newer visual, MSEG and five-layer mixer work is split across further open PRs (#6–#9), and must be reconciled before integration; none should be described as merged into main.

The existing architecture report describes a JUCE AudioProcessor prototype, not a completed modular multi-engine instrument. The existing test report records some successful Linux tests and earlier Windows CI runs, but explicitly says Bitwig host validation, maximum-load CPU profiling and several stress/security checks are not yet verified.

Immediate next engineering gate:
1. Audit and reconcile PR #2 with PRs #6–#9; avoid merging overlapping branches blindly.
2. Upgrade JUCE only after a controlled build/licensing review; JUCE 9.0.7 is the current upstream release identified in the December 2026 review, but this is not yet a tested project upgrade.
3. Integrate the five-layer mixer and MSEG through stable parameter/state APIs.
4. Build a Windows VST3 artifact and validate it in Bitwig with MIDI, automation, preset save/reopen and audio output.
5. Only then begin the next engine milestone.

## Research references

- Xfer Records, Serum 2 product and engine workflow: https://www.xferrecords.com/products/serum-2
- Serum 2 feature overview (mixer, multi-bus FX, modulation, three oscillators, clip sequencer): https://static.xferrecords.com/Serum%202%20What%27s%20New.pdf
- JUCE 9 feature overview: https://juce.com/whats-new/
- JUCE releases and 9.0.7 notes (7 December 2026): https://github.com/juce-framework/JUCE/releases
- Bitwig devices, modulation, MPE, multitouch and CLAP/VST support: https://www.bitwig.com/overview/devices-and-plugins/
- MIDI 2.0 / VST3 ecosystem background: https://oudio.io/articles/midi-2-0-what-plugin-creators-need-to-know

---
This roadmap is a target specification, not a claim that all modules have been implemented or tested. Each feature must pass code review, automated tests and host validation before release.
