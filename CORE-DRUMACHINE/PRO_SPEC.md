# CORE//DRUMACHINE PRO — Product & Engineering Specification

Owner / original product concept: Edgars Dzenis  
Target: Windows 11 x64, VST3, JUCE/C++, Bitwig Studio 6 and other VST3 hosts.  
Product direction: one integrated PRO instrument, not separate editions or disconnected modules.

## Product identity

CORE//DRUMACHINE combines a visual sample-discovery workflow, fast performance-oriented beat programming, and a deep modular modulation system designed especially for techno, progressive techno, hypnotic techno, electro and experimental rhythm design. Its interface remains original: graphite/black surfaces, restrained orange/yellow accents, compact but readable controls, and a 4×4 pad centre.

Nerve by Xfer Records is a functional reference for workflow concepts only. Do not copy its source, assets, interface, presets, factory library, or proprietary implementation. CORE//DRUMACHINE must have its own DSP, interaction design, terminology and sound identity.

## Nerve-inspired workflow concepts to build in an original way

1. **Fast pad workflow** — 16 primary pads, instant audition, MIDI note mapping, drag/drop sample assignment, random/next/previous sample audition, pad mute/solo and per-pad settings.
2. **Per-step sound shaping** — step lanes for velocity, pitch, filter cutoff, resonance, gate/length, pan and timing offset; editing one lane at a time as well as a compact multi-lane overview.
3. **Per-pad pattern independence** — each pad can have its own pattern length, playback direction, rate/division, phase offset and pattern chain. Support polymeter and polyrhythm without forcing every lane to share 16 steps.
4. **Groove extraction and library** — capture timing/velocity feel from supported loop/slice sources, apply groove templates globally or per lane, save and recall user grooves.
5. **Performance Repeater** — real-time retrigger/stutter for selected pads or groups, tempo-synchronised divisions from bar fractions to fast rolls, momentary/latch modes, probability and fill variations. Repeater must follow the selected groove and avoid clicks at retrigger boundaries.
6. **Loop slicing and rearrangement** — detect transients, create editable slices, map slices to pads or sequencer steps, shuffle/reorder/reverse slices, and sync loops to host tempo using selectable stretch modes.
7. **Sound sculpting** — per-pad multimode filter, resonance, multi-stage envelope with curve/tension, gate control, pre-rendered destructive processing and live automatable processing as distinct workflows.
8. **Sidechain groove** — internal sidechain source selection and ducking envelope with attack/release/amount, plus optional external sidechain input if the host layout supports it.
9. **Flexible routing** — pad-to-bus, send effects, stereo outputs and a clear routing matrix. Design for up to 8 stereo output pairs where host support permits.
10. **MIDI integration** — MIDI learn, assignable pad notes, MIDI CC control, pattern trigger notes and optional MIDI output for sequenced notes/CCs.

## Modular Drum Modulation Engine — a key differentiator

The instrument must feel like a modular synthesizer built specifically for drums. Modulation is not an optional decoration: it is a core workflow.

### Modulation sources
- Multiple tempo-synced and free-running LFOs per pad and global bus.
- LFO shapes: sine, triangle, saw up/down, square, sample & hold, smoothed random and user-drawn curve.
- ADSR / multi-stage envelopes with adjustable curve and retrigger modes.
- Velocity, aftertouch, note pressure, note number, random, step probability, step index, host transport phase and macros.
- Envelope followers for audio-reactive movement.

### Modulation destinations
- Sample start/end, playback speed/pitch, reverse probability, amplitude, pan, filter cutoff/resonance, distortion amount, reverb/delay send, transient amount, grain size/density and effect parameters.
- Per-step modulation amount and per-pad modulation depth.
- Bipolar/unipolar mapping, amount, offset, smoothing, quantisation and slew.

### Routing and interaction
- A modulation matrix with source → amount/curve → destination assignments.
- Drag-connect visual patching as a later UI layer, with the matrix remaining accessible for precise editing.
- Modulation preview/animation and clear indicators on modulated controls.
- Macro knobs that can control several destinations at once, with ranges and inversion.
- All assignments and modulation states saved in the DAW project and exposed for host automation where appropriate.

## Advanced Sample Editor

- Non-destructive start/end, loop, fade-in/out, reverse, tune, pitch, gain and pan.
- Multi-layer pads with velocity zones and round-robin/random layer selection.
- Transient detection, editable slice markers, slice audition and slice-to-pad / slice-to-sequencer workflows.
- Time stretch modes: resample, transient-preserving slice, and granular pitch-preserving stretch.
- Destructive/pre-calculated sound design tools: bit/sample-rate reduction, saturation, clipping, ring modulation, AM/FM, wavefolding, spectral freeze, resynthesis and subharmonic generation. Render results to a new sample and preserve undo/source.
- Waveform zoom, selection, loop markers, transient markers and clear playback position.

## Advanced Sequencer

- 16/32/64 steps and independent per-pad lengths.
- Pattern banks A–H, pattern chain/song mode, scene switching and host automation.
- Probability, ratchet, flam, step repeat, micro-timing, swing, humanise, velocity and gate.
- Euclidean rhythm generation, randomisation with lock/protect controls, fill generator, polymeter and phase rotation.
- Per-step parameter lanes and modulation locks.
- MIDI drag export and audio render/export for patterns and individual pads.

## PRO FX Rack and mixer

- Per-pad insert chains, group buses, sends and master chain.
- Filter, transient shaper, saturation/distortion, bitcrusher, compressor, EQ, reverb, delay, chorus/flanger/phaser, stereo width and limiter.
- Internal sidechain/ducking, envelope shaping and parallel processing.
- Wet/dry, bypass, reorder, preset save/load and modulation of effect parameters.
- CPU-aware oversampling options and quality modes.

## Smart Sample Engine

- Multiple user-selected library folders with persistent paths and rescan.
- Fast metadata index, waveform/preview cache, search, tags, favourites and category filters.
- Similarity map using measurable features (duration, peak/RMS, spectral centroid, spectral rolloff, zero-crossing rate, transient density and embeddings only if a real model is integrated).
- Explainable kit generation: genre/role filters, similarity/contrast controls, lock selected pads, regenerate unlocked pads and audition before commit.
- Never label heuristic matching as AI. Any AI/embedding feature must identify the actual model and run locally or with explicit user consent.

## Performance, reliability and project integration

- Audio-thread code must avoid blocking I/O, file scanning, allocations and UI locks.
- Sample loading and waveform analysis happen off the audio thread; publish immutable prepared sample data safely.
- Parameter changes use atomic or JUCE parameter/state mechanisms with stable IDs.
- Save/restore all kits, sample paths, pad settings, modulation, patterns, grooves, routing and FX state.
- Host tempo/transport sync, MIDI input, MIDI learn and automation.
- Deterministic state recall, safe handling of missing samples, bounded memory use, voice limits and graceful fallback for unsupported formats.
- CI must compile the VST3 and upload a versioned artifact. A successful CI build is not equivalent to a verified Bitwig runtime test.

## Current implementation snapshot

The current branch is an early development build, not a finished PRO instrument. Existing code includes a 16-pad sample playback foundation, basic folder browser, a 4-lane/16-step host-synced sequencer, master level, sample path state recall, and a first per-pad LFO foundation with amplitude/pitch/pan destinations. These controls are only an initial subset of the full modulation architecture above.

## Implementation order (single PRO product)

1. Stabilise audio-thread/sample-data ownership, state recall and VST3 host loading; add regression tests.
2. Complete per-pad voice controls and modulation foundation: gain/pan/pitch/reverse/start/end/envelope/filter; add multiple LFO shapes, sync, destinations and modulation matrix.
3. Upgrade sequencer: independent lane lengths, per-step velocity/pitch/gate/probability/ratchet/microtiming, groove and pattern chains.
4. Build loop slicing, transient detection and time-stretch workflows.
5. Add performance Repeater and fill controls.
6. Build per-pad FX, buses, sends, sidechain and master rack.
7. Expand Smart Sample Engine with indexed multi-folder library, similarity map and explainable kit generator.
8. Finish MIDI learn/output, drag export, presets, visual feedback, CPU profiling and Bitwig validation.

All features belong to the same CORE//DRUMACHINE PRO product. Ship only tested increments; do not describe roadmap items as implemented until code and host validation confirm them.
