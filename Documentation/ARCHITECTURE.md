# CORE//SYNTH Architecture Review

## Current system

The current implementation is a JUCE AudioProcessor with a fixed 16-voice
Synthesiser, APVTS parameters, and synthesis/filter/effect processing in
`Source/PluginProcessor.cpp`. The editor and controls live in
`Source/PluginEditor.cpp`. Factory preset metadata and algorithmic parameter
generation are in `Source/FactoryPresets.cpp` and
`CORESynthAudioProcessor::loadFactoryPreset`. Tests are in
`Tests/SynthTests.cpp`.

The existing code is a prototype, not a modular five-engine architecture. Its
Texture names are not sample/granular engines, its Harmonic engine is a fixed
three-partial additive oscillator, and modulation is a fixed set of seven
routes. See `AgentReports/IMPLEMENTATION_REPORT.md`.

## Proposed target

Retain the JUCE/VST3 host shell and stable existing IDs while separating
parameters, voices, engine renderers, modulation, filters, effects, preset
storage and GUI. Four generator lanes are proposed; each selects one of five
engines, keeping the present four-oscillator resource envelope while allowing
multiple engine types to be combined. Start spectral generation with a
time-domain additive bank; add FFT/STFT processing only as a distinct,
latency-reported feature.

Signal flow: MIDI -> bounded voice allocator -> selected generator lanes ->
voice mix -> voice filters -> stereo sum -> fixed-order effects -> master
output. All file/sample/table creation happens off the audio thread. New
parameters and preset/state values are versioned; existing released parameter
IDs are not repurposed.

## Approval gate

The technical and visual proposals are in `AgentReports/TECHNICAL_SPEC.md` and
`AgentReports/DESIGN_SPEC.md`. Fifteen specialist reports are summarized with
source limitations in `AgentReports/RESEARCH.md`; current feature status and
tested/not-tested boundaries are in `IMPLEMENTATION_REPORT.md` and
`TEST_REPORT.md`.

**No new engine implementation has started.** The next step is user approval
of the engine lane model, JUCE baseline, parameter/state compatibility policy,
signal graph and staged order in `TECHNICAL_SPEC.md`. After approval, implement
only the accepted design in small, testable milestones.
