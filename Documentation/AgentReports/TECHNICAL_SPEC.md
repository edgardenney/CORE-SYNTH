# CORE//SYNTH Technical Specification

**Status:** proposal only. The user requested approval before implementation of
the new architecture. Existing parameter IDs and current audible behavior are
compatibility contracts until a migration is approved and tested.

## Proposed architecture

```text
VST3 / JUCE AudioProcessor
  ├─ Static host parameter registry + versioned state/preset migration
  ├─ MIDI/event adapter and bounded 16-voice allocator
  ├─ Per voice: up to four generator lanes
  │    ├─ Analog
  │    ├─ Digital (PM/FM, AM/RM, phase distortion in milestones)
  │    ├─ Spectral (additive harmonic bank first)
  │    ├─ Wavetable
  │    └─ Sample / Granular
  ├─ Modulation sources, destinations and fixed-capacity route snapshot
  ├─ Voice filters -> master mix -> fixed-capacity 8-slot effects rack -> output
  └─ GUI pages, preset browser, meters and nonblocking asset-management UI
```

Four lanes are proposed to preserve the current four oscillator slots and
bound engine cost. Each lane selects an engine; the five engines are available
across the instrument, rather than five independent always-running engines per
voice. Parallel engines can be combined by using more lanes. Measure CPU and
memory before raising voice/lane/grain/table caps.

The user has since supplied a product reference with three main oscillator
modules, dedicated sub/noise and two filters. Treat that as a UI/product
requirement for the next design reconciliation, not as implemented behavior.
Before building the next engine, decide whether the three main modules replace
the four-lane proposal, while keeping sub/noise as separate bounded generators
or lanes. Dedicated sample/wavetable assets and controls must remain truthful
and realtime-safe.

## Module boundaries

- `PluginProcessor`: buses, APVTS, host state and event routing only.
- `Parameters`: immutable IDs/ranges/defaults and normalization/formatting.
- `Core`: voice allocation, render contexts, deterministic random and bounded
  buffers.
- `Engines/{Analog,Digital,Spectral,Wavetable,Sampler}`: engine-specific state
  and DSP with a shared no-allocation render contract.
- `Modulation`: source definitions, fixed-capacity routes, validation and
  per-voice/global evaluation.
- `Filters` and `Effects`: prepared DSP nodes with explicit routing, bypass,
  smoothing and latency reporting.
- `Presets`: stable IDs, versioned factory/user schema, validation and
  migration; parsing and file I/O run off the audio thread.
- `GUI`: page components, control families, displays, browser and accessibility.
- `Tests`: focused unit/audio, state/migration, GUI and performance suites.

## Signal graph

MIDI -> voice allocation -> up to four selected generator lanes -> voice mix ->
voice filter 1/2 -> stereo voice sum -> up to eight ordered rack slots -> master
output. The user requested a 50-effect catalog, with no more than eight modules
active at once. Rack slots need enable/bypass, order, input/output level and
wet/dry mix; effect-specific parameters are visible for the selected module.
Keep current drive/delay/reverb behavior available during migration. The rack
must prepare resources off the audio callback, report any processing latency,
and stay within profiled CPU/memory budgets. Define stable host parameter IDs
or a versioned state/automation policy for per-slot effect changes before
implementing the full catalog. Spectral generation starts as a time-domain
additive bank (zero FFT frame latency); any STFT processing must be a separate
feature with measured and host-reported latency.

## Parameter/state compatibility

- Keep current IDs and meanings: `oscN_level`, `oscN_detune`, `oscN_pan`,
  `oscN_type`, `oscN_engine`, filter, ADSR, LFO, matrix, global and FX IDs.
- Never silently assign a new meaning to an old enum index or retype a parameter.
  Add versioned IDs/aliases and a state migration if engine selection expands.
- Keep host parameter lists static after plugin initialization. Current
  modulation uses eight fixed APVTS slots with automatable source, destination
  and depth. Continuous oscillator/filter/master/FX parameters are available as
  destinations; discrete selections and envelope times are not yet targets.
- The planned effects rack has eight fixed slots selecting from 50 effect types.
  Keep slot identities and state migration stable when a different type is
  selected. Every declared effect control needs a real DSP destination; do not
  silently map unrelated effect parameters to generic placeholders.
- The user clarified that “mapping” means internal modulation assignment, not
  external MIDI Learn. Current sources are one LFO, the ADSR envelope and
  velocity, with eight routes. The requested direction includes an assignable
  macro bank, multiple LFO/envelope sources, custom MSEG/path modulation and
  performance sources such as note/velocity. Add these as static parameter
  topology or versioned state data without dynamic host parameter registration;
  determine exact counts and macro persistence before implementing them.
- Factory presets need persistent stable IDs; array position must not be the
  serialized identity. The current algorithmic generator must be frozen or
  converted to static data before it becomes a released library contract.
- Imported preset files are untrusted: cap bytes/parameter count, allow-list
  IDs, reject NaN/Inf, clamp or reject out-of-range values and write atomically.

## Realtime invariants

- No heap allocation, blocking locks, file I/O, unbounded parsing, logging or
  UI calls on audio callbacks.
- Prepare voices, tables, grain pools, effect buffers and smoothers before play.
- Publish immutable engine/sample/table assets through a bounded handoff and
  reclaim replaced assets away from the audio thread.
- Clamp frequencies/resonance/feedback and validate output finiteness.
- Profile release builds at maximum configured voice/lane/route/effect counts.
  Caps are chosen from measured budgets, not guessed.
- Smooth audible parameter changes; distinguish block-rate and audio-rate
  destinations to control compute cost.

## Staged delivery

0. Baseline: golden old-state fixtures, stable-ID inventory, realtime audit,
   CPU/alias benchmarks and Windows+Linux tests.
1. Core refactor and analog engine correctness: shared waveform math, PWM,
   noise/sub, unison/anti-aliasing, filters and parameter smoothing.
2. Digital engine: PM operator graph first; add AM/RM/PD after stable parameter
   semantics and alias tests.
3. Spectral additive engine with harmonic UI and morphing. Defer STFT processing.
4. Wavetable creation/import, mipmaps, interpolation and safe asset swapping.
5. Sample engine first, then granular engine with explicit bounded grain pool.
6. General modulation routes/sources and accessible drag-to-assign UI.
7. Expanded filters/FX, versioned user preset library and release tooling.

Each milestone must remain buildable and pass focused tests. No milestone after
the architecture document starts until the user approves this proposal.

## Decisions for architecture approval

1. Approve four selectable generator lanes as the initial routing/resource
   model, or request a different lane/engine combination model.
2. Approve keeping JUCE 8.0.8 pinned for the first refactor, with JUCE 9 as a
   separately tested future upgrade.
3. Approve preserving all old parameter IDs/meanings and using versioned aliases
   for new engine selection/state.
4. Approve fixed-order global effects and additive (non-FFT) spectral synthesis
   as the initial latency-safe signal graph.
5. Approve the staged order above, with measurable CPU/memory caps set only after
   benchmarks on Windows.
