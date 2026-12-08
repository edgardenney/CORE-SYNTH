# CORE//SYNTH Implementation Report

Inventory of code actually present in the inspected working project:

- JUCE/C++ polyphonic instrument with 16 voices and four oscillator slots.
- Oscillator choices currently include Analog, Harmonic, Texture A and
  Texture B. Analog has sine, saw, square and triangle; saw/square use PolyBLEP.
- Harmonic is a fixed small additive sum. Texture A/B are experimental formulas,
  not general spectral, wavetable, sample or granular engines.
- Two serial state-variable filters; ADSR, one LFO and seven fixed modulation
  destinations.
- Per-oscillator level/detune/pan, master output, glide, transpose and pitch
  bend; drive, delay and JUCE reverb.
- OSC, MIX, FX, MATRIX, GLOBAL and PRESETS UI pages; the factory catalog
  defines 200 named/genre-tagged presets and generates parameters
  algorithmically from metadata.
- APVTS state save/restore and a Windows x64 VST3 build workflow.

Not implemented: five independently selectable complete engines, true
wavetable/sample/granular loading, FM/PM/AM routing, spectral FFT processing,
8 LFOs/envelopes, MSEG, step sequencer, random/S&H sources, aftertouch,
drag-and-drop matrix, favorites/user preset management, preset compatibility
migration/versioning, resizable responsive GUI and complete VST3 validation.

Known validation: Linux core tests and GUI tests passed in the inspected
working project; a Windows x64 VST3 and configured audio tests passed in GitHub
Actions run 48143932682. The host was not launched in Bitwig, and no
performance/CPU profiling claim is made here. Public `main` contains a
different, older starter project; development work is isolated on
`copilot/windows-test-20261208`.
