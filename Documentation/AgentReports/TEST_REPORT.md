# CORE//SYNTH Test Report

## Verified

- Linux: CMake build of the test target succeeded.
- Linux: `ctest --output-on-failure` passed audio, state, preset and DSP tests in
  the inspected working tree.
- Linux/Xvfb: editor attachment, layout, tab, preset filtering and waveform
  GUI tests passed in the inspected working tree.
- Linux DSP tests confirm velocity-to-oscillator-level and velocity-to-drive
  modulation routes alter rendered audio; GUI tests confirm route source,
  destination and depth controls update APVTS parameters.
- Windows: GitHub Actions run `48143932682` built the x64 VST3 and test target
  and passed its configured audio tests.
- Windows: run `48263163019` built the x64 VST3 and passed configured tests for
  the pulse-width milestone. The later modulation-matrix change has not yet
  been through Windows CI.
- Windows artifact contained
  `CORE_SYNTH.vst3/Contents/x86_64-win/CORE_SYNTH.vst3`, a PE32+ x86-64 binary.
- pluginval's current documented default/minimum strictness is 5; it was not run
  against this artifact.

## Not verified

- Loading the artifact in Bitwig or another DAW.
- Host automation gestures and restoration in a live DAW.
- CPU usage under maximum polyphony, modulation, granular density or effects.
- ASan/UBSan, race analysis, exhaustive parameter fuzzing or long-duration
  audio stress.
- AU/macOS builds and other Windows hosts/architectures.

## Required gates for future milestones

- Focused engine waveform/frequency/aliasing tests and finite-output checks.
- State round-trip and old-state migration tests for every new parameter group.
- Automation attachment tests, preset load/undo/state tests and GUI layout tests.
- Windows and Linux CI on every integration change; run plugin validation where
  the SDK/test environment supports it.
- Manual Bitwig MIDI, automation, save/reopen, preset change and audio-output
  checks before claiming host compatibility.
