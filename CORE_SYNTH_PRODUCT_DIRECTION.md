# CORE//SYNTH — Product Direction

## Product concept
CORE//SYNTH is an original hybrid sound laboratory for electronic music producers, with progressive and hypnotic techno as the first sound-design priority. It must remain its own product identity: use other instruments only as broad usability and craft references, never copy their layouts or visual identity.

## Design principles
- Compact, clear, professional interface with readable controls and deliberate spacing.
- Dark graphite foundation with restrained teal, violet and amber accents.
- No overlapping labels, values, controls or panel headings.
- Prefer coherent workflows and high-quality sound over adding many unfinished features.
- Preserve existing user presets and parameter compatibility wherever practical.

## Product pillars

### 1. SOUND DNA
A unified hybrid sound engine combining analog-style synthesis, FM, wavetable, granular and sample playback. Explore a Morph workflow for transitioning between related sound states and building evolving timbres.

### 2. MOTION ENGINE
Tempo-aware modulation, flexible LFOs and envelopes, editable modulation curves, and evolving movement suitable for progressive and hypnotic techno. Synchronization must follow the host tempo in Bitwig.

### 3. FX LAB
A high-quality effects environment covering saturation/distortion, delay, reverb, filtering, multiband processing, stereo shaping and transient control. Support reusable effect chains/presets.

### 4. SOUND VISUALIZER
Useful real-time views for oscillator waveforms, spectrum and modulation movement. Visuals should communicate the actual sound and modulation state, not be decorative only.

## Development order
1. Fix existing UI defects and ensure all controls/labels/values have correct bounds and visibility.
2. Validate oscillator mode switching (analog, FM, phase distortion, wavetable, sample and granular) and verify that only relevant controls appear.
3. Validate filters, envelopes, modulation and host tempo synchronization.
4. Improve sound quality, stability and CPU performance.
5. Develop SOUND DNA/Morph as a coherent workflow.
6. Expand FX LAB with tested processing modules and saved chains.
7. Add visualizer improvements and a useful preset browser/library.
8. Build and test Windows x64 VST3 in CI, inspect rendered screenshots and run the complete automated test suite before sharing a test build.

## Release and repository rules
- Work on `coresynth/ui-layout-label-spacing` until explicitly agreed otherwise.
- Do not merge to `main` without the user's explicit permission.
- Do not call a build release-ready until the VST3 bundle, tests and rendered editor screenshots have been checked.
- The user will test builds in Bitwig 6 Producer and provide feedback.
